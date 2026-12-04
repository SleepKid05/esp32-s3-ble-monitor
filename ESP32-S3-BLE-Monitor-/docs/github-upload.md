# 第一次上传 GitHub

Git 用来管理本地版本；GitHub 用来托管和分享仓库。下面两种方式选一种即可。

建议仓库名称：`esp32-s3-ble-monitor`。

建议描述：`ESP32-S3 BLE desktop monitor with an ST7789 display and NVIDIA GPU telemetry.`

## 方式一：网页上传

1. 注册/登录 GitHub，打开 https://github.com/new 。
2. Repository name 填 esp32-s3-ble-monitor，Description 填上面的描述。
3. 需要分享给所有人选 Public；只供自己和指定协作者访问选 Private。
4. 本项目已经有 README 和 .gitignore，建仓库时保留这些初始化选项关闭，先创建空仓库。
5. 点击 Create repository。
6. 在空仓库页面点击 uploading an existing file；已有文件时可用 Add file → Upload files。
7. 打开本项目根目录，上传里面的文件和 src、pc、tools、docs 文件夹，保持相对结构。
8. 确认 README.md 和 platformio.ini 位于 GitHub 仓库根目录，而不是多套一层文件夹。
9. 提交说明填写 `Initial working BLE desktop monitor`，提交文件。
10. 刷新仓库页面，应看到文件列表和自动显示的 README。

ZIP 是本地分发包，发布源码时先解压再上传；GitHub 不会把上传的 ZIP 自动展开成项目文件。

网页上传时 .gitignore 不会替你筛掉文件。使用整理后的干净目录，勿把旧工程的 .pio、.venv、__pycache__、日志或整个工具链一起拖进去。

## 方式二：Git 命令行

需要电脑终端能执行 git。若没有，请安装 Git for Windows，再重新打开终端。

先按上面的步骤创建一个没有初始化文件的空仓库。在本项目根目录打开 PowerShell：

```powershell
git init -b main
git status
git add .
git diff --cached --stat
```

若首次提交提示缺少身份，只对本项目设置自己的名字和邮箱；希望隐藏真实邮箱时，可从 GitHub Settings → Emails 复制自己的 noreply 地址：

```powershell
git config user.name "YOUR_NAME"
git config user.email "YOUR_GITHUB_EMAIL"
```

提交并推送：

```powershell
git commit -m "Initial working BLE desktop monitor"
git remote add origin https://github.com/YOUR_USERNAME/esp32-s3-ble-monitor.git
git push -u origin main
```

将 YOUR_USERNAME 和邮箱/名字占位符替换为自己的值；仓库地址以 GitHub 新仓库页面显示的 HTTPS 地址为准。出现 GitHub 身份验证时按凭据管理器或浏览器提示操作。

如果已有 origin，先运行 git remote -v 核对，不要盲目覆盖。首次推送出现远端已有提交时，也不要直接 force push；先核对是不是建仓库时额外创建了 README。

## 后续更新

修改后从项目根目录执行：

```powershell
git status
git add .
git diff --cached --stat
git commit -m "Describe your change"
git push
```

## 发布前说明

本整理包没有附带用户专属 MAC、绝对本机路径、原始蓝牙扫描日志或旧版本工程。
尚未替项目指定许可证；如果希望允许他人以某种许可证使用和分发，再按自己的意愿添加 LICENSE 文件。依赖库保持各自的许可证。

参考：
- https://docs.github.com/en/repositories/creating-and-managing-repositories/creating-a-new-repository
- https://docs.github.com/en/repositories/working-with-files/managing-files/adding-a-file-to-a-repository
