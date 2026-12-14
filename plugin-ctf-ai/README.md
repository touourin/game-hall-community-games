# 夺旗 · AI 对战

大厅插件 API v1。1–3 名玩家组队，队员可在开赛前点击位置换位，开赛后每人固定操作一个单位。队长选择阵容，空位由补位 AI 接手。经过金旗自动拾取，带回蓝色基地得 1 分。400 回合后按分数排名。

长按方向键、WASD 或触屏方向按钮可连续移动，松开停止输入。空格攻击附近敌人，攻击时不拾旗。携旗时不能攻击，按 E 放下旗子。

沿用 `ctf/workspace/engine.py`、15 份参赛程序和公开基准。1–14 个 AI 对手各自控制一队；地图尺寸随阵营数变化。每回合约 160 毫秒。普通移动默认选择拾旗动作，攻击根据移动前的公开信息选目标，由裁判在所有人移动后检查距离与遮挡。旗子使用独立随机源。

## 大厅接入

- 在大厅根目录运行 `python game-hall-community-games/build_bots.py --plugins plugin-ctf-ai`，使用 C++20 的 g++，可用 CXX 指定。随大厅镜像构建时自动执行；本机无需在玩家开局时编译。
- `seat {unit}`：调整自己的队内位置（从 0 开始）。`challenge {opponents, ally}`：队长从 roster 选择 1–14 个对手和补位程序。阵容来自服务端白名单，不接受外部程序或文件名。
- `input {direction, button}`：方向 U/D/L/R/S，按钮 main（攻击）、alt（丢旗）或空字符串。服务端按发送者身份取单位，保留短按并逐步重复长按。失焦、断线或暂停清除输入。
- 队长可调用 `pause {}`、`resume {}`。掉线由 AI 补位，全员离线暂停，恢复时重新同步。旁观者只读。公开比分和地图，不公开随机源、程序内部信息或待执行指令。
- 结算使用大厅胜负战绩，队员共享胜负，退出和超时弃权者不计入胜者。对局记录保存队员、阵容、地图种子、步数和比分。

## 素材与来源

[meow-ai-arena](https://github.com/chen-006/meow-ai-arena) · MIT，详见 LICENSE。角色形象设计参考：小叶子XIYZ（B 站）；美术和制作：喵了个猫了个咪了个猫。体素 GLB 和建模 JSON 见 models；头像来自同一组模型，部分使用通用代形。地图生成规则在 backend，场地、单位和动态效果在 frontend/board.ts 绘制，不依赖外部网站或本地原工程。

<details><summary>大厅图标 · 768 × 768 WebP</summary>

`frontend/assets/catalog-dark.webp` · Generate one square 1:1 opaque game hall icon, no text. Photoreal industrial design tabletop miniature, satin gunmetal bevels on a low double stepped rounded square graphite base with inset silver edge, slight top down 3/4 studio product view, camera high at 55 degrees, board turned by 20 degrees. A tabletop capture the flag strategy game with a single prominent folded vermilion red flag on a slim silver pole fixed in the square center tile of a graphite grid, two small matte silver pawn tokens on opposite sides of the board, two low rectangular obstacles. Neutral blacks and greys dominate 85%, just one restrained accent. Premium engineered precision, soft specular highlights, realistic occlusion shadows on a seamless near-black matte backdrop to every edge, subject entirely centered within 84% of image. No characters, lettering, logos, border, glows, decorative symbols, no extraneous objects.

`frontend/assets/catalog-light.webp` · Create the matching light mode icon for this exact game. Keep the composition, camera, square framing, shapes, positions, detailing, single colorful accent and all game objects exactly the same. Swap graphite surfaces to warm porcelain ivory and pale silver, use medium-grey details for contrast, keep any black and white ball intact. Bright light grey seamless background to every edge, elegant soft daylight, occlusion shadows, photorealistic premium product render. No text, logos, or added objects.

</details>
