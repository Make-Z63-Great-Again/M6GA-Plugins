# 阶段 D 一级候选验收

**四项均保留三级。** 对照插件仓 `e23d2b9` 与 C2.01 底座 `e611f8b9`，在这两份基线上验证下述修正。四项都有原生状态，但目前没有一项能在 WLM 退出后同时维持效果、保存原厂修改，并在明确关闭时恢复原厂。没有变更加载级别，也没有可计入的线程或内存回收量。

按 [插件生命周期](PLUGIN_LIFECYCLE.md) 的要求，正常 STOP、故障和关机仍须回滚。底座路径以下均相对 `src/platform/z63_c201/`，`MS/` 指其中的 `module_services/`。四项业务服务都是独占绑定。`MS/services.c` 的 `fx_z63_module_service_resource` 对匹配令牌的 DETACH 和 PANIC 都调用同一个 `stop()`，`fx_z63_module_services_stop_all` 也会停止持有租约的服务。单独删去插件退出清理仍会触发底座回滚。绕过服务回滚则会破坏故障恢复。

## 逐项结论

| 候选 | 当前状态及退出行为 | 本次修正 | 转一级前还需证明 |
|---|---|---|---|
| `grid_unlock` | `MS/grid.c` 的 `grid_activate` 把 d16/g17 选择交给 `MS/core/grid.c`。插件轮询 `GRID_STATUS` 保存两个索引，退出主动关闭，`fx_grid_stop` 也会撤下菜单并清空两值。真机分支的 `fx_grid_is_unlocked` 读取解锁请求，菜单可能仍在等待 `fx_z63_grid_tick` 重试发布。 | 显式关闭前采样一次，两端和关闭位一起保存。拒绝未确认的启用写入。STOP 清空后的迟到回调不能恢复索引。 | 分别确认两个菜单发布成功。让独立持有者按代次接收选择变化并唤醒保存，跨重新启用拒绝旧回调，关闭可撤销发布。 |
| `lang_switch` | `MS/core/language.c` 持有 RAM 原值和解锁标志，手选变化仍由 WLM 轮询 `LANG_STATUS`。退出调用 `LANG_RESTORE`，`fx_language_stop` 也会撤销覆盖。 | 仅解锁时也先取得原始语言对。读 RAM 失败返回 `FX_INTEGRITY`，避免把零值当作选择。显式关闭先记住最近手选，再恢复原值。 | 原始快照与当前语言对的所有权独立于租约，能通知完整、可验证的变更并唤醒保存。恢复失败不得报告成功。 |
| `hlrange` | `MS/core/highlight_metering.c` 按值保留偏移，但 `fx_highlight_stop` 清零。插件 `m3_close` 注销照片和视频滑块，`z63_menu_svc.c` 在解绑时按令牌清理控件和队列。 | 按当前句柄、页面、范围和步长验收事件。用 `native_menus/menu3_ops.c` 的 `reg_slider` 按令牌和 ID 更新原控件，避开 `menu3_registry.c` 的 `SET_VALUE` 回送事件。关闭先清零，部分测光路径失效时仍撤销已请求清零的偏移，并保留错误返回。 | 将已验证的共享偏移、两个控件及通知交给同一独立持有者。两端更改须同步并保存，旧事件不得跨代生效，停用及故障恢复零偏移。 |
| `theme` | `MS/core/ui_theme.c` 的 `fx_theme_stop` 丢弃事务并回退已发布的主题。字体另走 `z63_font_runtime.c`，解绑只清 cookie，RESTORE 操作针对当前活动表。主题可遮住 HIF 句柄，缓存也可能继续引用字体。 | STOP 到达时取消待应用选择，阻止新的 HIF 发布。先退占用字体表的主题，回退失败或活动句柄已变时不再尝试恢复和释放该字体。 | 统一管理主题事务、字体发布者和原厂表。需原子核对发布代次及所有权，验证显式关闭、故障、重启与缓存引用结束。仅在插件侧比较句柄无法消除查询到恢复之间的竞争。 |

## 复验

在插件仓根目录运行。PowerShell 的 `$py` 指向 Python 3.12，PATH 首项为 MSYS64 的 Clang 目录，`FENESTRA_SDK_DIR` 指向含上述修正的底座源码根目录。缺少编译器或源码时的跳过不算通过。

~~~powershell
& $py -B -m unittest discover -s tests -p test_oneshot_audit.py -v
& $py -B -m unittest discover -s tests -p test_cat_controls.py -v
foreach ($id in 'grid_unlock','lang_switch','hlrange','theme') {
    & $py -B -m unittest discover -s "plugins/$id/tests" -v
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
~~~

- `tests/oneshot_services.c` 链接四份真实服务及其平台实现，用宿主 RAM 和模拟路由检查服务停止、网格迟到选择、仅解锁语言的原值恢复、测光路径缺失以及主题回退。主题用例预置已发布表和未完成事务，不加载真实素材。
- `tests/oneshot_hlrange.c` 将插件端滑块实现接到真实 Menu v3 注册表，检查连续调整、双端同步、注销重开后的旧事件和解绑。
- `tests/test_oneshot_audit.py` 还复用各插件的宿主夹具，检查轮询间隔内手选后立即关闭、启用失败保护、主题延迟应用与 STOP 同时到达、字体句柄被替换。所有配置操作均使用内存模拟。

以上覆盖现行回滚契约。快速关闭采样只针对用户显式操作，不能保证突然断电前的最后一次选择已保存。主题扩展开关的页面可见性也不能证明资源已撤销。后续应在配套底座上验证独立交接成功、失败与代次隔离，再验收真机原厂菜单、首拍测光和休眠唤醒。本次未验证 RTOS 栈或镜像释放、QEMU、真机或性能。
