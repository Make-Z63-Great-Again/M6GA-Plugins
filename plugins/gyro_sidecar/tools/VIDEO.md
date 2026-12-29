# R4 运动数据、同步与减震核查

相机输出的同名 GCSV 供检查记录是否连续。它采用前三个通道、兼容方向和比例，未经物理标定。用同名 GRAW 保留的六个通道进行下面的操作。先把原片与侧车复制到电脑，所有输出使用新路径。文件名相同并不足以证明是同一次录像。

## 环境

在本目录使用 Python 3.10 或以上版本。解析 GRAW、标定和导出只用标准库。读取视频需要 FFmpeg，可用系统命令、指定 `--ffmpeg` 或安装 `imageio-ffmpeg`。图像对照依赖支持 ASCII 输出的 `vidstabdetect`。测试使用 FFmpeg 9.0 与 libx264。

```sh
python3 -B -m unittest discover -v
python3 -B gyro_calibrate.py inspect DSC_0001.graw --csv channels.csv
python3 -B gyro_video.py timeline DSC_0001.MOV turns-video.json --raw DSC_0001.graw
```

`timeline` 对第一路视频做流复制，提取包 PTS 并按显示顺序排列。时间表以第一帧为零，保留源时间基和原始首帧 PTS。仅适用于每包一帧的素材。可变帧率、漏帧或量化后不等间隔的 PTS 不会自动选用标定档。慢动作、变速、转码剪切、跨文件分段、长录环满和代理文件需要另行核对。读不出 NEV 时，不要用其他编码格式的帧率替代。仅核查数据可单用 inspect。

## 物理标定

固定机身与镜头，关闭各项减震和动态裁切，使用独立测量的转台角度和方向。按 Gyroflow 坐标定义正转。静止至少 1 秒，再分别绕三个轴转动，每次转动前后留足静止余量。另做反向测试。不要重用拟合段。以下仅为 `turns.json` 格式示例，秒数从首个有效采样开始，必须换成实际区间和角度。

```json
{
  "still": [0,1],
  "fit": [["X",2,4,90],["Y",5,7,90],["Z",8,10,90]],
  "check": [["X",11,13,-90],["Y",14,16,-90],["Z",17,19,-90]]
}
```

```sh
python3 -B gyro_calibrate.py fit DSC_0001.graw turns.json profile.json --video turns-video.json
python3 -B gyro_video.py timeline DSC_0002.MOV video.json --raw DSC_0002.graw
```

工具从静止样本求零偏，积分各通道，再按各轴已知角度求带符号比例。反向验证及串轴误差超过 5%、通道不唯一、饱和、丢样或时间缺口会阻止出档。机身、固件、画幅、视频文件类型、尺寸、帧率和减震模式变化后重新核验。工具能自动核对的是 `rec_size`、`rec_file_type` 和帧率。训练和复核若同时使用错误角度或坐标，仍需独立基准识别。不要将合成测试档用于相机。

## 视频时间同步

推荐用三个或更多分散的外部同步标记。将同一物理事件的绝对 ticks 和画面相对首帧的秒数配成 `anchors.json`，格式如 `[[24000000,0.02],[72000000,2.02],[120000000,4.02]]`。两点只能拟合，无法独立检查残差。文件创建、首个样本和停录时间都不等于视频曝光时间。起始偏移、漂移需要按每段录像单独计算。

另可用固定远景、足够纹理和关闭减震的非周期转动估计同步点。整段都要有变化，至少留出 3 秒、60 个有效帧间隔。三个轴在相机坐标中分别指向右、下、前。根据实际标定确定 `--to-camera`，每个字符选择一个 GCSV 轴，小写取负。例中 `XYZ` 假定已按该坐标输出。焦距按实际裁切与画幅换算为像素，例中 1600 仅演示参数形式。

```sh
python3 -B gyro_sync.py DSC_0002.MOV DSC_0002.graw profile.json anchors.json --to-camera XYZ --focal-px 1600
python3 -B gyro_calibrate.py export DSC_0002.graw profile.json anchors.json aligned.gcsv --video video.json
```

自动同步在四段独立窗口内搜索画面转角与角速度积分的匹配。运动太弱、周期性歧义或残差偏大时停止。结果是候选同步点，应拿外部标记复核。开启减震时，画面与机身运动本来就可能不同，应使用独立同步标记。导出校验首尾覆盖、漂移和拟合残差，在实际样本范围内对零时刻做插值。没有早于或正好在首帧时刻的样本时拒绝补造。导出后在 Gyroflow 手动选择 aligned.gcsv，检查镜头配置、画幅及滚动快门参数，避免自动加载旁边的未标定 GCSV。

## 估算画面减震效果

```sh
python3 -B gyro_video.py compare DSC_0002.MOV motion.json --gcsv aligned.gcsv --focal-px 1600 --to-camera XYZ --mode off
```

按相同外部驱动、焦距和构图分别录制关闭、仅机身、仅镜头、仅电子减震的样片。无法独立关闭的组合标 `mixed`。模式 `off/ibis/lens/eis/mixed/unknown` 由操作者声明。报告中每个时间间隔的 `body` 是同步后机身角速度积分，`visible` 来自图像局部运动矢量拟合的小角度转动，`difference` 为前者减后者，单位均为弧度。先核对关闭组的差值，排除坐标、焦距、比例和同步错误，再对比其他组。工具始终写入 `actuator_telemetry=false`。

该模型假设远景静止、相机近似绕光心转动、像素近似方形、主点居中且畸变已控制。近景平移、主体运动、滚动快门、动态裁切、错误时间配对和镜头畸变均可产生假差值。差值不能用作 IBIS 位移、镜头 VR 行程或 EIS 裁切轨迹。三路机构的独立输出仍需各自传感器或控制器数据及实拍对照。
