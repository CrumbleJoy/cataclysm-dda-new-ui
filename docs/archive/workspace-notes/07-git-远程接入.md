# Git 远程接入

## 状态：已打通（2026-11-16）

| 项 | 状态 |
|---|---|
| 本地仓库 | ✅ `main` 分支，工作树干净，与 `origin/main` 同步（提交数见 `git log`） |
| 入库规模 | 11,321 个文件，`.git` 约 30 MB |
| remote | ✅ `git@github.com:CrumbleJoy/Cataslysm.git`（SSH） |
| SSH 认证 | ✅ `Hi CrumbleJoy! You've successfully authenticated` |
| 远程仓库 | ✅ 私有库已建，`main` 已跟踪 `origin/main` |
| 首次推送 | ✅ 11.8 秒完成，commit `366970d` |
| 远程核验 | ✅ 11,321 文件，`.ogg/.png/.ttf/.exe/.zip/.mo` 命中 **0** |

## 为什么必须用 SSH

- HTTPS 走 `github.com:443` 在本机代理下报 `CONNECT tunnel failed, response 502` / `Empty reply from server`，**推不上去**；
- SSH 的 `22` 端口实测可达；
- 所以 **remote 固定为 SSH，不要改回 HTTPS**。如果哪天换了网络环境想用 HTTPS，先 `git ls-remote` 试通再改。

## 日常推送

```bash
cd /e/game/Cataslysm
git status                    # 先看改了什么
git add -A
git commit -m "范围: 做了什么"
git push
```

首次推送时 `-u` 已建立跟踪关系，之后直接 `git push` 即可。

## 已知限制

**GitHub 连接器看不到这个仓库**：调用 API 返回 `404`，因为它是以 GitHub App 身份访问，而新建的 `Cataslysm` 没有被授权给该 App。这不影响 SSH 的 clone/push/pull。

如果需要连接器也能读写（例如让它代查 issue、代提交文件），去 <https://github.com/settings/installations> 找到对应 App → Configure → 把 `Cataslysm` 加进可访问仓库列表。

## 提交约定

- 每完成一件实质工作就提交，不要攒大提交。
- 提交信息用中文，第一行 ≤50 字，细节另起空行分条写。
- 不在仓库里放大文件；需要留档的二进制放 `archive/`（被 `.gitignore` 排除的目录除外）。
- 更新游戏本体（整体替换 `data/json`）时单独提交 `chore: 基线更新到 <build>`，便于回溯。
- 每次实质改动同步写 `logs/YYYY-MM-DD.md` 并在 `docs/05-变更记录.md` 顶部加一条。
