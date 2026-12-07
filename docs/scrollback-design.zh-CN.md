# Unix V6++ 滚动条与鼠标滚轮设计报告

本实现为 Unix V6++ 的 VGA 文本终端增加了 256 行历史记录、右侧滚动条和 PS/2 鼠标滚轮。滚轮每格移动 3 行，也可以点击滚动条轨道翻页、按住滑块拖动。查看历史时，程序仍可输出，输入回显会把视口带回最新内容。实现以仓库提交 `2d488d7f6b274e0e5b4acab4be39ec80b07fe73d` 为基线。[实验仓库基线](https://github.com/Elac7z1m/unixv6-v1/tree/2d488d7f6b274e0e5b4acab4be39ec80b07fe73d)

## 一、原有源码分析

| 路径 | 原有实现 | 与滚动相关的问题 |
| --- | --- | --- |
| 字符设备输出 | `Sys_Write` 调用文件管理器，字符设备 inode 将写入交给 `ConsoleDevice::Write`，再由 `TTy::TTWrite`、`TTStart` 和 `CRT::CRTStart` 显示 | `CRT::WriteChar` 直接写显存，`NextLine` 到底后把行号归零并清屏，旧内容随即丢失 |
| 键盘输入 | IRQ1 由 8259A 映射到 `0x21`，键盘处理程序从 8042 的 `0x60` 读取扫描码，`TTyInput` 入队并回显 | 原循环只检查输出缓冲是否有数据，启用鼠标后还需判断当前字节属于哪一个设备 |
| 显示分区 | `CRT` 和 `Diagnose` 都写映射到 `0xC00B8000` 的 VGA 文本显存，`trace` 系统调用切换诊断区和终端的高度 | 滚动范围、指针和滑块必须服从当前终端高度，否则可能覆盖诊断区 |

输出链路和原有换行、清屏逻辑分别见 [字符设备写入](https://github.com/Elac7z1m/unixv6-v1/blob/2d488d7f6b274e0e5b4acab4be39ec80b07fe73d/oos/src/dev/CharDevice.cpp#L107)、[TTY 输出与回显](https://github.com/Elac7z1m/unixv6-v1/blob/2d488d7f6b274e0e5b4acab4be39ec80b07fe73d/oos/src/tty/TTy.cpp#L100) 和 [CRT 换行与清屏](https://github.com/Elac7z1m/unixv6-v1/blob/2d488d7f6b274e0e5b4acab4be39ec80b07fe73d/oos/src/tty/CRT.cpp#L76)。键盘与诊断代码见 [键盘输入循环](https://github.com/Elac7z1m/unixv6-v1/blob/2d488d7f6b274e0e5b4acab4be39ec80b07fe73d/oos/src/tty/Keyboard.cpp#L40) 和 [原 trace 系统调用](https://github.com/Elac7z1m/unixv6-v1/blob/2d488d7f6b274e0e5b4acab4be39ec80b07fe73d/oos/src/interrupt/SystemCall.cpp#L491)。

原版还用输出队列的指针比较退格边界。光标列是无符号类型，列首执行 `m_CursorX--` 后，接着判断 `m_CursorX < 0` 无法检测下溢。可回看的终端需要让退格修改实际输出行，并约束它可以回退的范围，否则自动折行后容易擦错位置。[原 CRT 退格处理](https://github.com/Elac7z1m/unixv6-v1/blob/2d488d7f6b274e0e5b4acab4be39ec80b07fe73d/oos/src/tty/CRT.cpp#L90)

## 二、屏幕缓存、视口与滚动条

控制台保持 VGA 的 80 列物理布局。前 79 列用于正文，第 80 列用浅色块显示滑块、灰色字符显示轨道。正文保存在静态环形缓冲中，每个单元为一个 16 位 VGA 字，包含字符与颜色属性。最大屏高为 25 行，缓存分配 `(256 + 25) × 79 × 2 = 44,398` 字节。有效行数最多为当前屏高加 256，达到上限后通过移动首行索引淘汰最早的一行，只清理新行所复用的槽位。

设 `H` 是可见行数，`N` 是缓存中的有效行数，`V` 是视口首行。新输出光标落在第 `N − 1` 行，视口首行的范围是 `0 ≤ V ≤ max(0, N − H)`。视口在底部时跟随输出。浏览历史时，追加输出保留当前首行。环形缓冲淘汰最早行时，相应调整视口索引，正在看的行被淘汰后则停在当前最早的位置。

滑块高度近似为 `H × H / N`，取整后限制到 1 至 `H` 格。滑块顶端把视口首行的位置按比例映射到轨道。以 `H = 15`、`N = 75` 为例，底部视口首行是 60，滑块占 3 格。滚轮上拨一格后，首行退到 57，屏幕显示逻辑行 57 至 71。点击轨道按一屏移动，拖动滑块时使用反向映射计算新的视口首行。

`CRT::Render` 将当前视口投影到 VGA 显存，并在浏览历史时隐藏硬件文本光标。鼠标指针通过改变当前字符格的背景属性显示，移动后恢复旧格，历史缓存仍存放正文原有的字符与颜色。诊断开启时，默认分区为上方 15 行终端、下方 10 行诊断。关闭诊断可使用完整的 25 行。重新分区时重算视口和滑块，诊断代码清理分区边界。

## 三、鼠标输入与中断

```text
write → ConsoleDevice → TTy → CRT 环形缓冲 → VGA 视口
                                    ↑
滚轮或鼠标动作 → 8042 AUX → IRQ12 → PS2Mouse → 视口首行
```

`PS2Mouse::Initialize` 在装载 IDT 和建立内核显示映射后运行。它暂时关闭键盘和辅助通道，清理启动时残留的字节，读取 8042 命令字，再打开辅助通道。向鼠标发送命令时，先写控制端口 `0x64` 的 `0xD4`，再通过 `0x60` 发数据。驱动按 200、100、80 的顺序设置采样率，然后用 `0xF2` 查询设备 ID。ID 3 启用四字节 IntelliMouse 包，ID 4 按 Explorer 包解码，ID 0 使用三字节标准 PS/2 包并允许滚动条点击和拖动。等待端口有次数上限，收到 `0xFE` 时最多尝试发送三次。设备无响应时恢复键盘通道，鼠标 IRQ 保持屏蔽。[QEMU PS/2 设备协议实现](https://github.com/qemu/qemu/blob/master/hw/input/ps2.c)

成功完成初始化后，驱动置位 8042 的 AUX IRQ 使能位并在 8259A 上解除 IRQ12 屏蔽。IRQ12 接在从片 IR4，对应 IDT 的 `0x2C`。键盘和鼠标处理程序检查状态端口 `0x64` 的第 5 位，只读取各自来源的数据。完整鼠标包中，第一个字节包含按钮、位移符号和溢出标记，第二、第三字节为 X、Y 位移，四字节包增加滚轮位移。鼠标处理程序先向 8259A 从片发送 EOI，再向主片发送 EOI。

鼠标移动和滚轮只更新控制台状态。键盘回显与程序输出仍经过 TTY 队列。程序输出分批入队、刷新，每批最多 64 字节。短临界区保存并恢复进入时的中断标志，避免键盘中断在程序输出尚未提交时把队列当作待回显输入。回显记录每个可编辑字符占用的格数，退格可以跨越自动折行，也能一次擦除 Tab 展开的空格。换行或提交程序输出会建立新的退格边界。

## 四、构建与验收

检出包含本实现的分支后，按实际路径配置 `oos\tools\oosvars_mingw.bat`，再用项目自带的 Windows MinGW、NASM 和 Bochs 构建运行。以下命令从仓库根目录执行。

```bat
cd oos\tools
call oosvars_mingw.bat
call all.bat
call run.bat
```

两个 Bochs 配置中的鼠标已设为 `mouse: type=imps2, enabled=1`。运行后让 Bochs 捕获鼠标。多次执行 `ls` 或输出至少 30 行带行号的文本，再对照下表。构建后可核对 `kernel.bin` 字节数是否在修改后的引导程序可读取的 199 个扇区、即 101,888 字节内。[Bochs 鼠标配置文档](https://bochs.sourceforge.io/doc/docbook/user/bochsrc.html#BOCHSOPT-MOUSE) · [原引导扇区的 180 扇区设置](https://github.com/Elac7z1m/unixv6-v1/blob/2d488d7f6b274e0e5b4acab4be39ec80b07fe73d/oos/src/boot/boot.s#L121)

临时链接得到的内核是 94,208 字节，占 184 个扇区。原引导程序从 LBA 1 只读取 180 个扇区，因此将上限扩大至 LBA 199。超级块从 LBA 200 开始。第二阶段引导在调用全局构造函数前清零 BSS，避免末尾读取的扇区内容成为未初始化全局变量的初值。[超级块起始扇区](https://github.com/Elac7z1m/unixv6-v1/blob/2d488d7f6b274e0e5b4acab4be39ec80b07fe73d/oos/src/include/FileSystem.h#L75)

| 操作 | 预期结果 |
| --- | --- |
| 在有历史输出时向上拨一格，再向下滚到底 | 视口上移 3 行，滑块同步移动。到达底部后重新跟随输出 |
| 按住滑块拖到顶部与底部，点击滑块上方的轨道 | 拖动到达两端，点击向上翻一屏 |
| 浏览历史时继续输出，再键入字符 | 正文保持在当前历史位置，输入回显回到最新行 |
| 输出超过 256 行历史 | 只保留最近 256 行屏外历史，滚动停在最早仍保留的行 |
| 连续执行两次 `trace`，测试 Tab、折行和退格 | 两次切换分别扩大和恢复终端区，回显擦除对应字符，诊断区可继续输出 |

## 五、验证结果

- **编译与补丁。** 使用 Clang 的 `i686-w64-windows-gnu` 目标编译了 53 个 C/C++ 源文件，并用 NASM 汇编两个引导阶段。补丁已对基线文件运行 `git apply --check`，并用反向检查核对结果。
- **控制台与协议测试。** 在模拟显存和 I/O 端口中运行实际的 CRT、TTY 和鼠标处理代码，覆盖了历史淘汰、查看历史时持续输出、Tab 与跨行退格、`trace` 调整高度、鼠标重发和缺失设备的回退，以及双片 8259A 的 EOI 顺序。
- **Bochs 3.1 中断验证。** 临时测试镜像启动后，Bochs 记录了 `wheel mouse mode enabled`。测试写入 40 行编号文本，再将鼠标包写入模拟 8042 的 AUX 输出缓冲，由模拟 8259A 发出 IRQ12，进入内核处理程序。屏幕首行随滚轮从 26 移到 23，再回到 26，拖动滑块到顶端时移到 0。测试输出 `PASS IMPS2 HARDWARE IRQ12 WHEEL AND DRAG`。

同一套本机交叉构建流程下，修改版和基线在启动 Shell 前均进入 `Invalid Opcode!`。修改版已经运行到文件系统加载和 TTY 打开阶段。Bochs 3.1 无界面测试验证了设备、IRQ 和显存路径。项目原配的 Windows MinGW 与 Bochs 2.6 的完整 Shell 和主机鼠标交互仍待实机验收。
