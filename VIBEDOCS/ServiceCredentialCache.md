# macOS 桌面端自动登录凭据复用

在同一次运行中，从已开启自动登录的服务返回列表，再打开该服务时，
Vesper 会优先复用已获授权的凭据。每次进入仍执行服务原有的联网验证。
首次读取、应用更新或缓存失效后，macOS 仍可能要求钥匙串授权。
系统访问控制和持久化格式见 [NativeCredentialStore](NativeCredentialStore.md)。

## 范围与生命周期

`AppViewModel` 持有 `ServiceCredentialCache`。缓存只在 macOS 桌面端写入，
最多保留 32 项，按最近使用顺序淘汰。每项核对服务 ID、协议、地址、账号、
证书信任设置和隐私标记。缓存只在主线程操作，后台激活任务拿到当前服务的值副本，
在主线程核对激活代次后才能提交结果。

- Navidrome 在登录成功后复用已读取或成功保存的密码。WebDAV 复用成功读取或写入的密码。
  刷新服务列表时只更新 WebDAV 输出目标，选择目录或开始打包时才按需取得密码。
- Emby 和 Jellyfin 每次打开仍查询 SQLite。仅当自动登录有效、服务匹配且会话
  仍引用同一个合法的钥匙串 UUID 时，`SessionRepository::loadSession` 才复用令牌。
  会话删除后返回空，替换引用后重新读取。未传入 `TokenHint` 的调用方保持原有行为。
- 修改或删除卡片、切换账号、关闭自动登录、修改隐私标记和登录认证失败会清理对应条目。
  主动注销、切换隐私模式和应用退出会清空缓存。普通返回列表保留缓存。

缓存不写入文件、日志或 QML。条目释放时覆盖自身的字节缓冲区。网络请求和
正在使用的客户端可能仍持有独立副本。外部对钥匙串的修改不会主动通知缓存，
因此在钥匙串中直接改密或删除条目后，可以注销或完全退出应用使缓存失效。

## 回归验证

在项目的 Nix 环境中运行以下测试。测试使用临时钥匙串和本地模拟服务。

```sh
nix develop -c cmake --build build-nix --target app_viewmodel_state_test session_credentials_test
nix develop -c bash scripts/test-with-system-credentials.sh --test-dir build-nix -R '^(app_viewmodel_state|session_credentials)$' --output-on-failure
```

测试在首次登录后移除测试条目，验证再次进入仍能发起认证，并检查注销、隐私模式、
认证失败和会话替换后的行为。测试不操作真实服务的授权弹窗。
