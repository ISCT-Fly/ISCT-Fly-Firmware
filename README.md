# FlapFC 飞控板固件 + 网页测试台

扑翼飞控板（**30 × 30 mm、4 层、STM32F446RET6** 版）的固件和配套网页，分两部分：

- **固件**（`src/`、`include/`）：上电自动跑一遍自检，结果从 USB 虚拟串口和调试串口同时输出，之后进入命令行；同时接收 [ISCT-Fly-Remote](https://github.com/ISCT-Fly/ISCT-Fly-Remote) 地面站的无线遥控（nRF24L01+）。
- **网页测试台**（`docs/`）：用浏览器通过 USB 直接连板子，实时显示每个传感器的数据和 IMU 姿态，控制电机和舵机，一键运行自检，**一键烧录最新固件**。挂在 GitHub Pages 上，打开网址就能用：<https://isct-fly.github.io/ISCT-Fly-Firmware/>

## 烧录固件

**最简单：在网页上烧录。** 用电脑版 Chrome / Edge 打开测试台，连上板子，点“固件更新”里的“烧录最新固件”。网页会让板子进入 Bootloader，擦除、写入、读回校验，板子重启后自动重新连接，大约 15 秒，不需要 VS Code、PlatformIO 或任何驱动。第一次烧录时浏览器会弹窗让你选择 “STM32 BOOTLOADER”，以后不再询问。也可以选本地的 `.bin` 文件烧录（`.pio/build/*/firmware.bin`，带不带 DFU 后缀都行）。

“最新固件”就是 `master` 分支最新一次提交编译出来的：每次推送到 `master`，GitHub Actions（`.github/workflows/pages.yml`）会跑单元测试、编译固件，把 `firmware.bin` 和网页一起发布到 GitHub Pages。所以改完代码 `git push`，一两分钟后网页上就能烧到新版本。网页会显示板子上的固件和最新发布各是哪个提交（`git` 短哈希），不一致时提示“有新版本”。

**什么时候需要按键**：全新的空白板子（芯片里没有程序），或者烧进去的固件跑不起来（连不上串口）。这时按住 BOOT（SW3）插上 USB，等 2 秒松开（或者按住 BOOT、按一下 RESET 再松开 BOOT），板子就停在 ROM Bootloader 里，再点网页上的烧录按钮。Bootloader 固化在芯片里，烧录中途失败或断线都不会变砖，重来一次即可。

**烧录按钮是灰色的**：先看按钮下面的提示。提示“页面脚本还没有加载”，说明浏览器还拿着旧版网页的缓存，按 Cmd+Shift+R（Windows：Ctrl+F5）强制刷新一次。发布时 CI 会给脚本地址加上提交号，以后的更新不会再出现这种情况。

## 编译

这是一个标准的 [PlatformIO](https://platformio.org/install) 工程，macOS / Linux / Windows 用法相同。仓库里只有应用代码，ST 的 HAL 库和编译器由 PlatformIO 在第一次编译时自动下载。

```sh
pio run                      # 编译
pio run -t upload            # 用 USB 线烧录（默认环境 dfu，不用按键，见下）
pio run -e stlink -t upload  # 用 ST-Link 烧录（背面测试点 SWDIO / SWCLK / GND / 3V3）
pio device monitor           # 打开控制台（USB 虚拟串口）
pio test -e native           # 在电脑上跑无线控制规则的单元测试
```

**USB 烧录不用按键**：默认环境是 `dfu`。上传前 `upload_dfu.py` 会在板子的 USB 串口上发 `dfu`，板子自己重启进 ROM Bootloader，然后 dfu-util 写入，写完自动重启。前提是这个串口没有被别的程序占着：**网页测试台连着板子时，先在网页上点“断开”**（或关掉页面），串口监视器也要先关。串口被占用时上传会说明是哪个程序占着，并等 20 秒，这期间也可以手动进 Bootloader（按住 BOOT、按一下 RESET 再松开 BOOT）。空白板子或固件跑不起来时只能这样手动进。

固件的 `git` 短哈希由 `build_info.py` 在编译时写入（有未提交的改动时带 `+`），开机横幅和 `info` 里都能看到。

在 VS Code 里用 PlatformIO 扩展打开本目录，直接点 Build / Upload / Monitor 即可（默认走 USB；有 ST-Link 时环境选 `stlink`）。

macOS 上烧录和串口都不需要装驱动，串口设备名形如 `/dev/cu.usbmodemXXXX`。Apple Silicon 机器上如果提示需要 Rosetta，执行 `softwareupdate --install-rosetta`。Windows 上用 DFU 烧录时，如果 dfu-util 找不到设备，需要用 Zadig 给 “STM32 BOOTLOADER” 装 WinUSB 驱动。

## 网页测试台

**使用**：板子烧好固件、插上 USB 后，用电脑版 **Chrome 或 Edge** 打开页面，点“连接板子”，在弹出的列表里选板子的串口。Safari 和 Firefox 不支持 Web Serial，连不了板子。不接板子时可以点“演示数据”先看看界面。

**语言**：右上角的 “English / 中文” 按钮切换中英文，立即生效，不会断开板子，选择会记在这台电脑的浏览器里。第一次打开时按浏览器语言选（中文浏览器显示中文，其他显示英文）。给别人发英文版可以直接用 `https://isct-fly.github.io/ISCT-Fly-Firmware/?lang=en`。

页面内容：

| 区域 | 用途 |
|---|---|
| 模块状态 | 晶振、电源、I2C、IMU、气压计、ToF、无线、SD 卡、USB 各一个状态标记，综合自检结果和实时数据 |
| IMU 姿态 | 三维姿态示意，横滚 / 俯仰 / 航向角，加速度和角速度曲线 |
| 气压计 | 气压、温度、相对高度曲线 |
| 电源 | 电池电压、3V3、MCU 温度、USB 和充电状态 |
| 中断线 | 五根传感器中断线的实测脉冲频率，对照预期值 |
| 编码器 | 计数、速度、A/B 相电平 |
| 执行器 | 电机占空比滑块（需先解锁，带上限和停止键），三路舵机脉宽滑块 |
| 自检 | 运行全部或单项自检，结果表 |
| 无线 | 2.4 GHz 各信道能量扫描图 |
| 控制台 | 固件的原始文本输出，可手动输入命令 |

**电机安全**：电机只有在点了“解锁电机”之后才响应滑块；网页每 0.15 秒重发一次设定值，固件 0.6 秒收不到就自动停机并上锁，所以关掉页面、拔线、把页面切到后台都会让电机停下。运行任何自检也会先停电机。

**无线遥控时**：地面站的无线帧在控制执行器时（见“无线遥控”），网页的电机和舵机控制会锁定并提示，固件也会拒绝 USB 的 `M` / `S` / `arm`。

**尚未实现**：ToF 测距。固件目前只检查 VL53L1X 是否在线，网页上没有距离读数。

### 发布到 GitHub Pages

由 GitHub Actions 发布（`.github/workflows/pages.yml`），网页和编译好的固件一起上线。一次性设置：仓库 Settings → Pages → Source 选 **GitHub Actions**。之后每次推送到 `master` 自动发布，进度在仓库的 Actions 页里看。

免费账号只能给公开仓库开 Pages。Web Serial 和 WebUSB 都要求 HTTPS，GitHub Pages 自带。

本地预览（localhost 也允许 Web Serial / WebUSB）：

```sh
pio run && python tools/export_web_firmware.py   # 可选：让“烧录最新固件”用本地编译的版本
python -m http.server 8000 --directory docs
```

然后打开 `http://localhost:8000`。`docs/firmware/` 是本地生成的，不提交。

## 无线遥控（ISCT-Fly-Remote）

飞控上电自检后，nRF24L01+ 一直处于接收状态，接收 [ISCT-Fly-Remote](https://github.com/ISCT-Fly/ISCT-Fly-Remote) 地面站（UNO R4 Minima + nRF24）以 50 Hz 发来的控制帧，并在自动应答（ACK payload）里回传状态：解锁 / 掌控 / KILL 标志、每秒收到的帧数、电池电压、电机实际输出、编码器计数。帧格式见 `include/rf_proto.h`，从 Remote 仓库原样拷贝，两边必须一致。

| 参数 | 取值 |
|---|---|
| 频道 / 速率 | 76（2476 MHz）/ 250 kbps，可用 `rf ch`、`rf rate` 临时修改（重启恢复），必须和桥接端一致 |
| 地址 / 校验 | `FLY01`，5 字节 / 16 位 CRC，自动应答 + 动态长度 + ACK payload |
| 发射功率（应答） | `rf pa 1` = −12 dBm（默认，和桥接端的 LOW 一样），0–3 可调 |

控制规则（`src/rf_ctl.c`，有单元测试）：

| 情况 | 飞控的动作 |
|---|---|
| 收到有效帧 | 由无线掌控执行器，三路舵机跟随帧里的脉宽；USB 的 `M` / `S` / `arm` 被拒绝（`disarm` 始终有效） |
| 从 USB 掌控切换到无线 | 先停机上锁，等无线自己解锁 |
| ARM 0→1 且油门为 0 | 解锁；油门不为 0 时拒绝。ARM 一直为 1（例如失联恢复、飞控重启后）不会自动解锁 |
| 已解锁 | 油门交给 `act_motor_live()`，原有的 0.6 秒看门狗同样有效 |
| KILL | 立即停机上锁并锁存，直到收到一帧 flags = 0 |
| 无线掌控中 1 秒没有有效帧 | 停机、上锁、舵机回中（1500 µs），控制权交回 USB |
| 主机关闭 USB 串口 | 无线掌控时不停机（无线有自己的失联保护） |

`rf` 命令查看链路状态：谁在掌控、每秒帧数、丢帧、被拒绝的帧、芯片重新初始化次数。自检、`t`、`rfscan` 会占用射频芯片，结束后固件自动重新进入接收；运行它们时电机会先停。

## 适用硬件

引脚对应嘉立创EDA 工程 Kero-Hardware 里的 `ControllerBoard_30x30_4L_backup`，固件用到的 41 个 MCU 信号已逐一对照该板的网表核对一致。**只适用于 30 × 30 这一版**，同一工程里的缩小版引脚和器件不同。

| 功能 | 引脚 |
|---|---|
| LED 绿 / 蓝 / 红（高电平亮） | PB1 / PB2 / PB10 |
| nRF24L01+（SPI1） | PA5 SCK，PA6 MISO，PA7 MOSI，PA4 CSN，PA3 CE，PC4 IRQ |
| BMI088（SPI3） | PB3 SCK，PB4 MISO，PB5 MOSI，PB6 ACC_CS，PA15 GYRO_CS，PB12 ACC_INT，PB7 GYRO_INT |
| I2C1：BMP388（0x76）+ VL53L1X（0x29） | PB8 SCL，PB9 SDA，PC15 BARO_INT，PC5 TOF_XSHUT，PB0 TOF_INT |
| SD 卡（SDIO 1-bit） | PC8 D0，PC12 CLK，PD2 CMD |
| 舵机 1/2/3（TIM2，50 Hz） | PA0 / PA1 / PA2 |
| 电机 PWM（TIM1_CH1，20 kHz） | PA8 |
| 编码器（TIM3） | PC6 A，PC7 B |
| 电池电压 / 充电 / USB 插入 | PC0（VSYS÷2），PC2，PA9 |
| USB FS | PA11 DM，PA12 DP |
| 调试串口 USART3，115200 8N1 | PC10 TX，PC11 RX（背面测试点） |

## 第一次上电

1. 先**不接电机和舵机**。固件不会自己驱动它们（只有输入 `servo` / `sweep` / `motor` 命令才会动），但第一次上电还是空载更稳妥。
2. 插 USB（或接电池并打开电源开关）。三颗 LED 依次亮一遍（绿→蓝→红），然后自检约 5 秒。
3. 结束后：**绿灯常亮 = 没有失败项，红灯常亮 = 有失败项**；蓝灯每秒闪一下表示程序在跑。红灯快闪 = 程序异常（HardFault）。
4. 打开 USB 虚拟串口（波特率随意），会自动重新打印一遍自检报告。也可以用 3.3 V 串口线接 PC10/PC11。

## 自检内容

| 项目 | 判定依据 |
|---|---|
| HSE 晶振 | 8 MHz 晶振起振并锁相到 168 MHz；不起振则退回内部 RC 并报 FAIL |
| 3V3、VSYS | 用内部基准反推 VDDA；VSYS 为 0 时提示电源开关关闭 / 仅 USB 供电 |
| I2C 总线 | 空闲电平、地址扫描 |
| BMP388 | 芯片 ID、气压温度是否合理、INT 脉冲计数 |
| VL53L1X | 型号 ID、XSHUT 拉低后是否掉线、INT 空闲电平 |
| BMI088 | 加速度计 / 陀螺仪 ID、寄存器回读、静止时 \|a\|≈1 g、两路 INT 脉冲计数 |
| nRF24L01+ | 寄存器读写、实发一包（验证 CE、IRQ、16 MHz 晶振）、2.4 GHz 能量扫描（天线通路） |
| SD 卡 | 初始化、卡信息、分别在 400 kHz / 8 MHz / 24 MHz 下读块 0 |
| USB | 是否被主机枚举、VBUS_DET 电平 |

没有自动覆盖、需要手动测的：舵机输出、电机驱动、编码器、ToF 实际测距、SD 写入。

## 命令

| 命令 | 作用 |
|---|---|
| `help` | 命令列表 |
| `t` / `t <名称>` | 重跑全部 / 单项（clock power i2c baro tof imu rf sd enc usb） |
| `last` | 重新打印上一次完整报告 |
| `imu` `baro` `bat` `enc` `irq` | 实时读数，按任意键停止 |
| `rfscan` | 2.4 GHz 各信道能量分布 |
| `sdw` | SD 写入验证（把块 1 原样写回再校验，不改变卡内数据） |
| `servo <1\|2\|3\|all> <500..2500\|off>` | 舵机脉宽（µs） |
| `sweep` | 三路舵机 1500→1000→2000→1500 后关闭 |
| `motor <1..100> [ms]` | 电机占空比（%），默认 1 秒，最长 10 秒，按任意键立即停 |
| `led` | 依次点亮三颗 LED |
| `rf` | 无线链路状态；`rf ch <0..83>`、`rf rate <250\|1000>`、`rf pa <0..3>` 临时修改参数 |
| `dfu` / `reboot` | 进入 USB Bootloader / 重启 |

供网页或脚本使用的命令（见下节）：`stream`、`echo`、`info`、`arm`、`disarm`、`M`、`S`。

## 通信协议（USB 虚拟串口）

网页和固件之间就是一行一条的文本，自己写脚本也可以直接用。命令以回车结尾。

| 命令 | 作用 |
|---|---|
| `echo off` / `echo on` | 关闭 / 打开字符回显和提示符 |
| `info` | 返回一行 JSON：固件版本、`git` 短哈希、板名、芯片 ID、无线协议版本 |
| `stream <hz>` | 开始按 1–100 Hz 发送遥测，`stream 0` 停止。只走 USB，不走调试串口 |
| `arm` / `disarm` | 允许 / 禁止实时电机设定；`disarm` 同时停机 |
| `M <0..1000>` | 电机占空比（千分比），仅在解锁后有效；**0.6 秒内不重发就自动停机并上锁** |
| `S <1..3> <us>` | 舵机脉宽 500–2500 µs，`0` 为停止输出 |

除了上表这几条和 `rf`，其它任何命令都会先让电机停机并上锁。主机关闭串口或拔线时，固件自动停止遥测、恢复回显并停机（无线掌控时不停机）。

遥测每行一个 JSON 对象：

```json
{"t":12345,"a":[0.012,-0.003,1.001],"g":[0.12,-0.05,0.02],"it":27.1,
 "p":101325.0,"bt":26.80,"tof":1,"vs":3.980,"vd":3.301,"mt":31.2,"vb":1,"ch":0,
 "en":-12,"ea":1,"eb":0,"iq":[0,2,5012,502,251],"m":0,"s":[0,0,0],"ar":0,
 "ro":0,"rr":0,"rk":0}
```

| 字段 | 含义 |
|---|---|
| `t` | 上电后的毫秒数 |
| `a` / `g` / `it` | 加速度（g）、角速度（°/s）、IMU 温度（°C），BMI088 芯片坐标系 |
| `p` / `bt` | 气压（Pa）、气压计温度（°C） |
| `tof` | 1 = VL53L1X 应答且型号 ID 正确 |
| `vs` / `vd` / `mt` | VSYS（V）、VDDA（V）、MCU 温度（°C） |
| `vb` / `ch` | VBUS_DET、CHG_DET 引脚电平（`vb`=1 时 `ch`=0 表示充电中） |
| `en` / `ea` / `eb` | 编码器计数（16 位有符号）、A/B 相电平 |
| `iq` | 中断脉冲累计数，顺序为 ToF、无线、陀螺仪、加速度计、气压计 |
| `m` / `s` / `ar` | 电机实际占空比（千分比）、三路舵机实际脉宽（µs，0 = 无脉冲）、是否已解锁 |
| `ro` / `rr` / `rk` | 无线正在掌控执行器、最近 1 秒收到的无线帧数、KILL 已锁存 |

没有应答的传感器对应字段为 `null`。IMU 每帧更新，ADC、气压计、ToF 在线状态每秒更新 10 次。其它以 `{"k":…}` 开头的行是事件（`hello`、`rfscan`），不以 `{` 开头的行是给人看的文本。

## 注意

- **电机直接接在电池上**（不经电源开关），`motor` 命令会让它真的转。先用小占空比，例如 `motor 10 500`。
- 舵机电源是 VSYS（电池电压），不是 5 V；只插 USB、电源开关关着时舵机没有电。
- SD 的 24 MHz 一档用的是轮询读取，失败只报 WARN，不代表硬件有问题；400 kHz 和 8 MHz 才是判定依据。
- 加速度计模长偏离 1 g、陀螺仪读数偏大只报 WARN（板子可能没放平或在动）。

## 代码结构

```
include/
  board.h                引脚定义和板级接口
  app.h                  各模块之间的函数声明
  rf_proto.h             无线帧格式（从 ISCT-Fly-Remote 原样拷贝）
  rf_drv.h, rf_ctl.h     nRF24 寄存器访问、无线控制规则
  stm32f4xx_hal_conf.h   HAL 配置（8 MHz 晶振、启用的外设）
  usbd_conf.h, usbd_desc.h
src/
  main.c                 启动流程、主循环、进入 Bootloader
  board.c                时钟、GPIO、SPI / I2C / 定时器 / ADC 初始化
  selftest.c             自检流程和结果统计，时钟 / 电源 / USB / 编码器测试
  sensors.c              I2C 总线、BMP388、VL53L1X、BMI088
  rf.c                   nRF24L01+ 自检和能量扫描
  rf_drv.c               nRF24L01+ SPI 读写（自检和无线链路共用）
  rf_link.c              无线链路：接收控制帧、ACK 回传状态、失联保护
  rf_ctl.c               无线控制规则（不依赖 HAL，单元测试见 test/）
  sdtest.c               SD 卡
  cli.c                  命令行
  telemetry.c            遥测数据流、电机实时控制和超时保护
  console.c              USART3 + USB 双路控制台
  usbd_*.c               USB 虚拟串口
  stm32f4xx_it.c         中断入口
  syscalls.c             C 库所需的最小系统调用
docs/                    网页测试台（GitHub Pages 从这个文件夹发布，所以必须叫 docs）
  index.html, style.css
  js/app.js              页面逻辑：解析数据、更新界面、发送控制命令
  js/link.js             Web Serial 连接，以及不接板子时的演示数据
  js/dfu.js              WebUSB DFU：擦除 / 写入 / 校验 STM32 ROM Bootloader
  js/flasher.js          “固件更新”卡片：最新固件、本地文件、进入 Bootloader、重新连接
  js/i18n.js             中英文切换：L(中文, 英文)、bi()、HTML 的 data-en 属性
  js/ahrs.js             姿态解算（陀螺仪 + 加速度计互补滤波）
  js/board3d.js          三维姿态示意
  js/charts.js           曲线图和柱状图
test/test_rf_ctl/        无线控制规则的单元测试（pio test -e native）
tools/export_web_firmware.py   把编译好的固件和清单放到网页旁边（CI 和本地预览用）
.github/workflows/pages.yml    推送到 master 时测试、编译、发布网页和固件
platformio.ini           工程配置
link_flags.py            把硬件浮点选项传给链接器（PlatformIO 的限制）
build_info.py            把 git 短哈希编进固件
upload_dfu.py            USB 烧录前让板子自己进 Bootloader（发 dfu 命令）
STM32F446RE.ld           链接脚本（ST 原版，加了 .noinit 段）
```
