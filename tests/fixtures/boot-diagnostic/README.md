# 开发诊断源码夹具

由原工程 diagnostics/ 中的源码迁入，供 tools/run_boot_diagnostic.py 的可选诊断模式使用。
不含镜像、日志、编译后的 JAR/DEX/ELF，也不进入生产 APK。
保留 review 目录名称以追溯来源。本次迁入的文件保持字节不变。
运行诊断仍需外部客体 root、工具链与相应状态；不能靠这些片段宣称完整启动或权限通过。
