# ESP32-S3 电子墨水屏阅读器

[English](README.md) · **简体中文** · [编译与使用](docs/Build.md) · [实测数据](docs/Performance.md) · [技术探索](docs/Development-Log.md)

[![ESP-IDF v4.4.7](https://img.shields.io/badge/ESP--IDF-v4.4.7-b43b35)](https://docs.espressif.com/projects/esp-idf/en/v4.4.7/esp32s3/get-started/index.html)
[![面板 ED078KC1](https://img.shields.io/badge/ED078KC1-300%20ppi-374151)](docs/Hardware.md)
[![许可 GPL-3.0-only](https://img.shields.io/badge/license-GPL--3.0--only-176451)](LICENSE)

这是一台基于 ESP32-S3 和商家改版 EPDiy V7 的 7.8 英寸、300 PPI 中文阅读器。选择这块屏幕，是为了让中文小字依然清楚，也给长篇正文留出足够的版面。电脑制书与设备阅读共用一套 C++ 排版引擎，通过实体键选书、翻页、跳章和续读。

| 书架 | 正文 | 章节目录 |
|:---:|:---:|:---:|
| [![双书书架](assets/preview/shelf.png)](assets/preview/shelf.png) | [![潮汐日记首页](assets/preview/page.png)](assets/preview/page.png) | [![按原文章名列出目录](assets/preview/toc.png)](assets/preview/toc.png) |

上图由主机程序读取[原创示例](examples/)并导出真实帧缓冲，点击可查看 1404 × 1872 原图。右上角横线表示无电量读数。预览仅展示排版，实屏对比度、闪烁和残影需另行观察。

## 项目背景与技术贡献

本项目旨在探索资源受限的嵌入式平台上高分辨率电子纸显示技术的应用，重点解决中文排版、屏幕刷新延迟、内存管理及残影累积等关键问题。

基于 ESP32-S3 与 EPDiy 开源框架，本项目主要开展了以下工作：

- **高分辨率显示驱动优化**：优化底层数据传输及刷新调度，在 1872 × 1404 分辨率下，原型机实测面板驱动耗时约 0.8 秒，预取正文快翻耗时约 1.2–1.3 秒。

- **中文阅读支持**：自主开发 C++ 分页引擎、紧凑型字库索引及 UTF-8 文本处理方案，实现桌面端与嵌入式设备共用排版核心。

- **刷新质量与速度协同优化**：系统评估不同刷新模式，通过动态刷新策略兼顾显示质量、刷新速度及残影控制。

- **可复用的开源技术资源**：公开固件源码、硬件适配经验、离线回归测试、性能测量数据及技术探索过程。

我们希望降低电子纸应用的开发门槛，为电子阅读器、低功耗信息终端、电子纸标牌及嵌入式人机交互系统提供可复用的技术参考。

## 做到了哪一步

| 功能 | 证据和边界 |
|---|---|
| ED078KC1、GPIO46 控电、16 位并口 | 同一套主板、转接板和屏幕通过实机验证，其他板卡待核对 |
| microSD、UTF-8、中文点阵与自定义分页 | 设备验证通过，电脑可复现制书、字宽折行和页面重建 |
| 双书续读、双向翻页、三级目录、跳章后返回 | 既有 Reader 完成实机验收，支持板载三键和 PCF8574T 五键 |
| 正文 Q38、箭头 DU22、定期清底、主动深刷 | 已在原型机验证，普通正文最多三次快翻，随后一次慢刷 |
| 电脑制书与 USB 导入 | 支持章号表、分块续传与读回核对。公开测试用临时目录模拟存储卡 |
| 全界面霞鹜文楷与电量图标 | 新固件已在实机进入书架，因外接按键断线，书架目视和开书复验尚未完成，电量估算待校准 |
| 长按 P3 轻睡 | 当前源码有实现，已编译并通过主机模拟，未烧录验收，整板待机电流未知 |
| 压缩页面缓存 | 独立试验已上板测速。当前 Reader 仍使用原始缓存 |

公开源码含有比设备已安装版本更新的候选功能。书签、EPUB、Wi-Fi 和深睡仍在[开发计划](docs/Roadmap.md)中。

## 不接硬件也能运行

在仓库根目录使用 Python 3.12 和支持 C++14 的 `g++`。先做离线测试。

```sh
python tests/run.py
```

在单独的 Python 虚拟环境里可继续生成两套字库，验证分页和缓存，再查看 `build/preview/` 下的画面。

```sh
python -m pip install -r requirements.txt
python scripts/fetch_fonts.py
python scripts/make_reader_font.py build/fonts/NotoSansSC.ttf build/fonts/font.bin --license-file assets/fonts/OFL-NotoSansSC.txt
python scripts/make_reader_font.py build/fonts/LXGWWenKai-Regular.ttf build/fonts/kai.bin --match-spacing build/fonts/font.bin --license-file assets/fonts/OFL-LXGWWenKai.txt
python tests/run.py --fonts build/fonts
```

固件使用 **ESP-IDF v4.4.7** 和仓库内的 EPDiy 修改版。进入已激活的 IDF 终端，在仓库根目录执行以下构建命令。

```sh
idf.py -C firmware/Reader -B build/reader -D IDF_TARGET=esp32s3 build
```

卡根目录 `reader/` 放 `font.bin` 和可选的 `kai.bin`，`books/` 放 UTF-8 TXT 或制好的 `.txt.rbook`。板载中键短按确认或打开菜单，上下键选书或翻页。外接 P3 短按返回，P4 点按或板载中键长按 1.5 秒松开可请求同页深刷。[详细安装、烧录前提与操作说明](docs/Build.md) · [测试范围](tests/README.md)

## 硬件组成

| 部件 | 本机配置 |
|---|---|
| 屏幕 | ED078KC1，1872 × 1404，40 针 FPC，样品标签 VCOM −1.50 V |
| 主板 | 商家改版 V7，ESP32-S3，16 MB Flash，8 MB 八线 PSRAM，CH340 |
| 转接 | 配套 34 针 FFC 与商家 34 转 40 针转接板 |
| 存储与输入 | SPI microSD、GPIO19 电阻梯按键、可选 PCF8574T |
| 供电 | 已验证 USB-C 供电及一次电池独立阅读，充电和保护参数仍需核实 |

**操作排线前断开主板供电、电池和 USB。** 相同分辨率、针数或 V7 名称不足以确认兼容。公开的是固件与硬件集成资料，未提供商家 PCB 生产文件。请先核对[引脚与安全说明](docs/Hardware.md)、[物料清单](hardware/BOM.csv)。刷屏状态不确定时停止，不能为补日志重刷。

## 数据如何走到屏幕

```mermaid
flowchart LR
    A["TXT 或预制阅读文件"] --> B["microSD 与字库索引"]
    B --> C["页首字节偏移和章节范围"]
    C --> D["阅读视图与双帧缓冲"]
    D --> E["Q38 / DU22 / 清底后 DU20"]
    E --> F["行队列与 LCD/GDMA"]
    F --> G["ED078KC1"]
    F --> H["完成核对与进度保存"]
```

EPDiy 提供显示库、板级定义、并口输出框架和波形数据。本项目加入中文制书与点阵排版、实体键交互、分书进度和跨重启显示事务。在显示链上对未变化像素逐个禁止驱动，用四张预计算驱动图供给 38 扫，检测队列读空，并把像素时钟与行周期分开设置。[架构与文件格式](docs/Architecture.md) · [上游与许可](THIRD_PARTY.md)

## 实屏速度

在 **40 MHz** 下，连续三次命中预计算的正文快翻，从受理动作到 GPIO46 拉低分别为 **1.192、1.331、1.203 秒**，其中面板驱动约 **0.798 秒**。第一次由 USB 触发，后两次来自实体下键。另一次自然慢刷到 LOW 为 **4.703 秒**，到进度写稳为 **5.271 秒**。菜单箭头两次移动均约 **0.860 秒**。

这些小样本不含手指按住按键的时间，也没有测量光学稳定时间。连续第四次快翻的淡影超过原型机的阅读要求，因此保留清底节奏。[实测边界与 CSV](docs/Performance.md) · [早期 GC16、GL16、DU 与灰带排查](docs/Development-Log.md)

## 参与项目

欢迎提交可复现的测试、不同板卡的证据和排版边界用例。请阅读[贡献指南](CONTRIBUTING.md)、[开发计划](docs/Roadmap.md)和[阶段记录](CHANGELOG.md)。

原创代码、文档和示例采用 [GPL-3.0-only](LICENSE)。感谢 [EPDiy](https://github.com/vroland/epdiy)、[ESP-IDF](https://github.com/espressif/esp-idf)、[Noto Sans SC](https://github.com/google/fonts/tree/main/ofl/notosanssc) 和[霞鹜文楷](https://github.com/lxgw/LxgwWenKai)。第三方组件、派生文件和字库保留各自许可，见[第三方声明](THIRD_PARTY.md)。
