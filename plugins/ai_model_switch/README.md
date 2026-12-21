# AI Model Switch

插件拥有主体到 IPU 槽位的映射、版本循环、模型文件名、状态机与菜单。
Port 只保留 `camera.ai.model` 的 IPU detect/apply/restore 特权原语。
模型文件放在 `A:\FENESTRA\MODELS\`，仓库不提交权重、固件或生成表。
规格表由 `host/z63_ai_layout.py` 在本地构建时生成，默认关闭。
