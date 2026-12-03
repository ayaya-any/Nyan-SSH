# Nyan SSH 与成熟开源 SSH 客户端能力对照

这份对照用于确定功能优先级，参考的是各项目公开的主打能力和常见工作流，而不是逐项代码级复刻。

## 参考项目

- [Tabby](https://github.com/Eugeny/tabby)：跨平台终端、SSH/SFTP、标签与分屏、配置导入、插件体系。
- [Electerm](https://github.com/electerm/electerm)：主机书签、SFTP、同步、代理与终端会话管理。
- [mRemoteNG](https://github.com/mRemoteNG/mRemoteNG)：连接目录、多协议标签页、凭据与批量连接管理。
- [PuTTY](https://www.chiark.greenend.org.uk/~sgtatham/putty/) / [KiTTY](https://github.com/9bis-net/kitty)：轻量 SSH、会话保存、端口转发、代理、日志。
- [WezTerm](https://github.com/wez/wezterm)：高性能终端、多路复用、SSH 域、可配置化。
- [Remmina](https://gitlab.com/Remmina/Remmina)：远程连接配置、标签页、插件式协议扩展。
- [Apache Guacamole](https://github.com/apache/guacamole-server)：无客户端远程访问、连接参数集中管理、会话录制。

## 能力矩阵

| 能力 | 成熟客户端常见做法 | Nyan SSH 当前状态 |
| --- | --- | --- |
| 密码 / 公钥认证 | 基础能力 | 已支持 |
| OpenSSH 新格式私钥 | 直接读取 `BEGIN OPENSSH PRIVATE KEY` | 已支持（libssh2 1.11.1） |
| SSH Agent | 使用系统 Agent，不落盘私钥 | 已支持 Windows OpenSSH Agent / `SSH_AUTH_SOCK` |
| 2FA / 动态口令 | keyboard-interactive 多轮问答 | 已支持，并在密码认证失败后自动尝试 |
| 主机密钥校验 | 首次确认、变更告警、按算法记录 | 已支持 TOFU 与按密钥类型记录 |
| 保活与断线恢复 | keepalive、指数退避重连 | 已支持，间隔和次数可配置 |
| 导入 `~/.ssh/config` | 复用已有 OpenSSH 工作流 | 已支持 Host 通配、Include、IdentityFile、端口、用户和保活 |
| 终端查找 | 回滚区搜索、上下跳转、高亮 | 已支持，包含当前匹配和全部匹配高亮 |
| 命令补全 | 命令名补全、历史排序、键盘导航 | 已支持内置命令 + 会话历史，保留远端原生 Tab |
| 会话日志 | 原始输出或可读文本记录 | 已支持原始终端输出日志，可自动记录 |
| SFTP | 浏览、上传、下载、重命名、删除 | 已支持基础文件管理 |
| 递归目录传输 | 拖入文件夹、保留目录树、可取消 | 尚未支持 |
| 端口转发 | 本地 / 远程 / SOCKS5 | 尚未支持 |
| ProxyJump / ProxyCommand | 堡垒机跳板 | 导入时显示到备注，尚未生效 |
| X11 / Agent 转发 | 高级远程开发工作流 | 尚未支持 |
| 终端鼠标上报 | vim / htop / TUI 鼠标操作 | 尚未支持 |
| 会话分组 / 标签 | 文件夹、标签、批量连接 | 尚未支持，当前仅有搜索和最近使用排序 |
| 配置同步 / 加密保险库 | 多设备同步、主密码 | 尚未支持，当前使用 Windows DPAPI 本机加密 |
| 插件 / 分屏 / 多路复用 | 扩展协议、面板布局、会话复用 | 尚未支持 |

## 本轮优先级理由

1. 认证和主机校验直接决定“能不能安全连上”，优先补齐 Agent、键盘交互和 OpenSSH 密钥兼容。
2. 保活、自动重连、终端搜索、命令补全和日志是高频日常操作，能明显降低长连接和排障成本。
3. `~/.ssh/config` 导入降低迁移成本，让已经使用 OpenSSH 的用户无需手工录入主机。
4. 端口转发、ProxyJump、递归目录传输和会话分组涉及新的网络层、任务模型或数据模型，留到后续独立迭代，避免半成品功能造成误导。

## 后续建议

- 本地 / 远程 / 动态转发与 ProxyJump，需要把 `SshConnection` 的 socket 层抽象成可插入的传输通道。
- 递归 SFTP 传输与并发队列，需要扩展 `SftpWorker` 的任务模型和进度聚合。
- 会话分组、标签和批量连接，需要扩展 `SessionProfile` 与侧边栏交互。
- 主密码 / 跨设备同步，需要先完成凭据封装格式与密钥派生设计。
- 终端鼠标上报，需要在 VT 解析器中实现 xterm mouse tracking 模式并增加安全开关。
