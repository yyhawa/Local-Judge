# Local Judge

> 来自一位北大大一学生，全程使用codex完成开发

> Built entirely with Codex by a freshman at Peking University.

一款面向 Windows 10/11 的轻量级本地编程评测器，支持 C++、C 和 Python。  
A lightweight local programming judge for Windows 10/11, supporting C++, C, and Python.

## 主要功能 / Features

- 本地代码编辑、编译与评测  
  Local code editing, compilation, and evaluation
- 题库管理与难度分级  
  Problem library management and difficulty ratings
- 运行性能统计与历史提交记录  
  Runtime performance statistics and submission history
- 自定义编译器及解释器  
  Custom compilers and interpreters

## 快速开始 / Quick Start

双击 `build/lj.exe` 启动程序。  
Double-click `build/lj.exe` to launch the application.

如需从源码构建，在项目根目录运行：  
To build from source, run the following command in the project root directory:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

## 使用说明 / Usage

本项目提供格式声明文件FORMAT.md，ai通过学习此文件可产出合法题目压缩包或题集文件夹，以导入Local Judge  
This project provides FORMAT.md, a problem format specification that AI tools can use to generate valid problem ZIP archives or problem-set folders for import into Local Judge.

详细说明参见Local Judge - 设置 - 使用指南  
For detailed instructions, go to Local Judge > Settings > User Guide.

## UI演示 / UI Demo

这里演示了暗黑主题色，你还有另外四种主题色可以选择  
The dark theme is shown below. Four additional themes are available.

![Local Judge demo1](demo/1.gif)

![Local Judge demo2](demo/2.gif)

![Local Judge demo3](demo/3.gif)

## 安全提示 / Security Notice

> 本程序以当前用户权限运行代码，请仅评测可信源码。  
> Submitted code runs with the privileges of the current user. Only evaluate code you trust.

## 额外说明 / Additional Notes

> release中的安装包捆绑了MinGW-w64与Python，如若不需要可自行删除。

> The installer provided in the release bundles MinGW-w64 and Python. You can remove them manually if they are not needed.