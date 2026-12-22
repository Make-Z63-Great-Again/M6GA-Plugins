# wav_shutter

Nikon Z6III C2.01（Z63-Ultra/Fenestra 移植）上的卡内 WAV 快门声插件。功能默认关闭；需要 Port 提供 `camera.photo.wav_shutter`、`z63.file` 与 `z63.menu` v1 服务。

卡片文件放在 `A:\FENESTRA\SND\SHUT1.WAV` 至 `SHUT4.WAV`。插件在 Port 侧完成有界文件读取后自行校验 RIFF/WAVE：只接受 PCM 16-bit、单声道或双声道、8–48 kHz、整个文件不超过 262144 B（48 kHz 单声道约 2.7 秒、双声道约 1.3 秒）、时长不超过 3 s。菜单固定显示在相机“声音”页；关闭、文件缺失、格式错误、服务不可用或播放失败时都回退原厂快门声。

插件拥有路径、菜单参数与全部中英文文案，通过 `camera.photo.wav_shutter` 只把已校验的 PCM 暂存到 Port 的有界缓冲区。Port 的同步声音钩子仍负责原厂播放回退和最终门控。

构建：

```powershell
$env:FENESTRA_SDK_DIR = '<M6GA-Fenestra checkout>'
python -B scripts/build_plugin.py wav_shutter --compile
```

宿主测试：`python -B tests/run_tests.py`。验证范围仅为主机测试、出包和 QEMU 冷启；真机需另看 `DIAG.TXT` 的 `worker_count`、`app_ready`、`menu_install`，并实际确认声音页行、四个 WAV 的播放/回退以及关闭开关后的恢复。
