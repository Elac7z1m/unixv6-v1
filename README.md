# Unix V6++ 文本终端滚动

终端右侧的滚动条支持点击轨道和拖动滑块。PS/2 滚轮每格移动 3 行，终端保留最近 256 行屏外历史。源码分析、设计和已完成的测试见[设计报告](docs/scrollback-design.zh-CN.md)。

## 1. 准备 Windows 构建环境

使用能运行仓库自带 32 位 MinGW、NASM 和 Bochs 2.6 的 Windows 主机或虚拟机。完整验收需要能操作 Bochs 窗口和鼠标。

在 Windows 命令提示符中获取 `main` 和原版基线。两个工作目录分别生成磁盘镜像，便于复现和对照。

```bat
git clone https://github.com/Elac7z1m/unixv6-v1.git
cd unixv6-v1
git worktree add --detach ..\unixv6-baseline 2d488d7f6b274e0e5b4acab4be39ec80b07fe73d
```

分别编辑两个工作目录下的 `oos\tools\oosvars_mingw.bat`。将路径换成当前工作目录的实际绝对路径。下面以主分支工作目录为例。

```bat
@set "oos_path=D:\unixv6-v1\oos"
@set "mingw_path=D:\unixv6-v1\MinGW\bin"
@set "nasm_path=D:\unixv6-v1\NASM"
@set "bochs_path=D:\unixv6-v1\Bochs-2.6"
```

保留脚本中的 `BXSHARE`、`partcopy_path` 和 `PATH` 设置。为两个工作目录各开一个命令提示符，从对应的仓库根目录执行下列命令。确认 `where` 显示正在使用仓库配套版本。

```bat
cd oos\tools
call oosvars_mingw.bat
where g++
where ld
where make
where nasm
where bochs
```

## 2. 生成镜像并启动

在两个工作目录的 `oos\tools` 下分别创建一份编号为 0000 至 0299 的测试文本。这里用 ASCII 和 Unix 换行，构建工具会把文件导入虚拟磁盘根目录。

```bat
powershell -NoProfile -Command "$lines = 0..299 | ForEach-Object { '{0:D4}' -f $_ }; [IO.File]::WriteAllText((Join-Path (Get-Location) 'v6pp-fs-edit-2022\workspace\programs\scroll-test.txt'), ($lines -join [char]10) + [char]10, [Text.Encoding]::ASCII)"
call clean.bat
call all.bat > build.log 2>&1
dir "%oos_path%\targets\objs\kernel.bin"
dir "%oos_path%\targets\UNIXV6++\c.img"
```

检查 `build.log` 中的编译、链接和镜像写入结果，并确认 `c.img` 刚刚生成。原版 `kernel.bin` 的引导读取上限为 92,160 字节，主分支为 101,888 字节。随后启动 Bochs。

```bat
call run.bat
```

两个版本都应进入 Shell。执行 `ls`，再执行 `cat /scroll-test.txt`。原版可以用来确认相同工具链和镜像流程下的启动、字符设备和键盘行为。

## 3. 验收主分支的鼠标与滚屏

按下 Bochs 工具栏的鼠标按钮以捕获指针。运行配置 `oos\targets\UNIXV6++\bochsrc.bxrc` 已启用 `mouse: type=imps2, enabled=1`。鼠标未响应时，先确认 Bochs 窗口已捕获输入，再看同目录的 `bochsout.txt` 是否记录了 `wheel mouse mode enabled`。

| 操作 | 通过条件 |
| --- | --- |
| 执行 `cat /scroll-test.txt`，把滚轮向上拨一格 | 视口上移 3 行，滑块同步移动，历史视口中的硬件文本光标隐藏 |
| 点击滑块上方的轨道，把滑块分别拖到顶部和底部 | 点击向上翻一屏，拖动到达最早保留行和最新输出，顶部无法继续上滚，最长保留 256 行屏外历史 |
| 停在历史位置后键入 `ls` 并按回车 | 键盘字符准确回显，视口回到最新输出，命令正常运行 |
| 在输入区键入 Tab 并退格，再让输入跨过第 79 列并退格 | Tab 展开的空格一次擦除，跨行退格返回上一行，提示符保留 |
| 连续运行两次 `trace` | 终端先扩展至 25 行，再恢复为 15 行。滚动条随终端高度调整，诊断区能继续显示 |
| 关闭虚拟机，用配置副本将 `type=imps2` 改为 `type=ps2` 再启动 | 标准三字节鼠标仍能点击、拖动，键盘能正常使用 |

对照运行结束后保留两份 `build.log`、两份 `bochsout.txt`，并保存主分支进入 Shell 后滚轮和拖动的截图或录屏。

## 4. 定位启动阶段的 Invalid Opcode

如果任一版本在 Shell 出现前报告 `Invalid Opcode!`，先确认使用了上面核对过的配套工具和刚生成的磁盘镜像。比较两个版本的日志，再从失败版本的符号表查找非法指令异常入口。

```bat
findstr /I InvalidOpcodeEntrance "%oos_path%\targets\objs\kernel.sym"
cd /d "%oos_path%\targets\UNIXV6++"
call debug.bat
```

`debug.bat` 需要路径中有带调试器的 `bochsdbg`。在调试器里对查到的 `InvalidOpcodeEntrance` 线性地址设置断点，用 `c` 继续。刚进入异常处理程序时，CPU 保存的异常现场从栈顶开始。用 `x /3wx $esp` 读取故障前的 EIP、CS 和 EFLAGS，用 `u` 反汇编保存的 EIP，并保留寄存器和失败版本的 `kernel.sym`。这些信息用于确定故障指令属于启动、进程切换还是其他路径。

当前已通过 32 位交叉编译和 Bochs 3.1 的 IRQ12 滚轮与拖动测试。同一套本机交叉构建流程下，原版和修改版都在 Shell 前触发 `Invalid Opcode!`。以上 Windows 原工具链和 Bochs 2.6 的完整交互验收仍待执行。
