# 圈地 · AI 对战

大厅单人挑战，1 名真人选择 1 或 3 个不同的 C++ Bot 同时行动。机器对手是本局的棋盘角色，不是平台账号。因而 `players` 为 1，`capabilities.ai` 关闭的是大厅的通用「添加 AI 空席」功能，不影响插件内选择真实 Bot。12 个模型与 Random、Greedy、Sparring 三个参照均可选择。

## 运行

- 在社区仓库根目录运行 `python build_bots.py`（Python 3.10+、支持 C++20 的 GCC；可用环境变量 `CXX` 选择 g++ 路径）。大厅镜像在构建阶段运行同一脚本，服务进程不需要编译器。
- `backend/roster.json` 是 ID 和名称的唯一对应表；`backend/bots/<id>.cpp` 为原始选手程序。生成的 `backend/bin/<系统>/<id>` 不入库。只启动名单中的本地程序，无网络接口、运行时下载或用户上传。
- 在大厅根目录运行 `python -m backend.app.games.validate_plugins`、`python -m pytest game-hall-community-games/plugin-land-ai/tests` 和 `npm --prefix frontend run test:run -- ../game-hall-community-games/plugin-land-ai/frontend`。实际对局测试需要先完成对应系统的编译。

## 对战和接入

进入房间时处于选人阶段，按人数、自己的席位、AI 名称选择，点击「开始实时对战」。3 秒倒计时后，服务端每 160 毫秒执行一次原版规则；按 WASD / 方向键或屏幕方向键移动，P 暂停或继续。自动前进，不能直接掉头。出界、碰头或轨迹被切断时重生；回到己方领地圈地。 详见 [规则](RULES.md)。

- `challenge`：`{ "seat": 0, "opponents": ["anchor-greedy"] }`。席位从 0 开始，服务器生成地图种子；其余席位按选中顺序排列。
- `input`：`{ "direction": "U" }`，允许 U/D/L/R，反向由原规则忽略。 `pause` 和 `resume` 无参数。所有动作限本局真人，观众只读。失去焦点或掉线暂停。
- `snapshot.game` 返回当前阶段、公开棋盘、座次、面积和重生次数。不传输未结算的输入、程序路径或进程信息。Bot 在独立子进程中接收同一公开局面，思考与真人输入并行；管道读写不阻塞大厅事件循环。断线重连继续同一盘。暂停超过 60 秒会释放 Bot 进程；继续游戏或从 Redis 恢复时根据当前棋盘重新初始化，不恢复 Bot 私有搜索缓存。
- 双人 40×40，四人 48×48，600 回合后按面积排名。唯一第一为胜，玩家并列第一为和；通过 `room.finish` 及 `outcome` 保存战绩，记录包含种子、对手、回合和得分。再来一局返回选人。
- `backend/rules.py` 与选手源码来自 [meow-ai-arena](https://github.com/chen-006/meow-ai-arena)（[MIT](LICENSE)）。`frontend/art.js` 保留像素猫、角色配色和立体岛屿；`frontend/board.js` 绘制领地、保护区、轨迹和行动方向，地图由 `make_start` 生成。

## 大厅图标

[深色版](frontend/assets/catalog-dark.webp) 和 [浅色版](frontend/assets/catalog-light.webp) 使用内置 imagegen 制作，均为不透明 768 × 768 WebP。浅色版以深色版为参考。

<details>
<summary>图标生成提示词</summary>

深色版：Generate one square 1:1 opaque game hall icon, no text. Photoreal industrial design tabletop miniature, satin gunmetal bevels on a low double stepped rounded square graphite base with inset silver edge, slight top down 3/4 studio product view, camera high at 55 degrees, board turned by 20 degrees. A 6 by 6 grid of dark square tiles inset into a rounded-square board. One bold continuous jade green right-angled path precisely follows the grid, encompassing a small stepped rectangular patch of muted jade enamel cells that represent claimed territory. A single matching raised jade arrowhead game token at the path tip. Strong legible territory-capture motif. Neutral blacks and greys dominate 85%, just one restrained accent. Premium engineered precision, soft specular highlights, realistic occlusion shadows on a seamless near-black matte backdrop to every edge, subject entirely centered within 84% of image. No characters, lettering, logos, border, glows, decorative symbols, no extraneous objects.

浅色版：Make a light theme colorway of this exact game catalog icon. Material swap ONLY: background to warm light grey studio sweep, dark metal layered base to ivory and pale satin silver, dark unclaimed grid tiles to pearl white. Retain green path and green claimed tiles in precisely the same pattern unchanged. Exact same geometry, lighting direction, square framing, angle, tile count, placement, dimensions and silhouette; do not move or add any objects. Retain photoreal contact shadows. No text.

</details>
