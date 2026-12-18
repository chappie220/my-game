# 阻塞与缺测

| 范围 | 负责人 | 问题及解除条件 |
| --- | --- | --- |
| Studio 角色实例化 | studio-cto | 当前桌面会话委派工具只接收任务名和说明。角色内容可作为任务说明执行。本机 CLI 的 V2 诊断已列出角色。后续用实际支持角色选择的会话复测角色指令注入和继承。 |
| 引擎桌面 ASan | build-ci-engineer | SDL 最小程序和运行时过去仍报告外部模块退出分配，见 [路线图](../docs/ROADMAP.md)。固定 ICD、窗口驱动和符号后复测定位。 |
| 其余技能行为实测 | test-engineer | 首次验收覆盖已记录的代表性输入。其余技能在首个对应功能任务中加入实际行为回归。 |
| Windows 工业城回放 | procedural-city-engineer | [DX12 扩展验证](reports/dx12.md)中 CPU 选址失败。需比对跨平台生成的区域配置键、候选厂址、园区占地与车辆扫掠约束，重跑 industrial.site、industrial.resume 及 runtime.industrial_commute。 |
