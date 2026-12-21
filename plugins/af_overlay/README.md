# af_overlay

Nikon Z6III C2.01（Z63-Ultra/Fenestra 移植）上的单点 AF 主体叠加插件。功能默认关闭；需要 Port 提供 `camera.af.subject_overlay` 与 `z63.menu` v1 服务。

插件拥有 `af_codec_gate_core` 策略、AF 选择/回滚状态机、设置键、菜单参数和中英文文案。Port 只保留原厂 `0x40509bdc` 上下文调用的同步薄钩子、原厂设置读取、item51 开关槽和有界菜单投影。缺少新鲜 telemetry、非单点 AF、过热、带宽不足或任一原厂接口异常时都保持安全关闭并回退原厂行为。

构建：

```powershell
$env:FENESTRA_SDK_DIR = '<M6GA-Fenestra checkout>'
python -B scripts/build_plugin.py af_overlay --compile
```

宿主测试：`python -B tests/run_tests.py`。真机需另看 `DIAG.TXT` 的 `worker_count`、`app_ready`、`menu_install`，并实际确认 AF 主体页新增行、关闭/开启回退和录制中不可切换；QEMU 通过不等同于真机可用。
