# 足球 · AI 对战

大厅插件 API v1。1–2 名玩家组队，队员可在开赛前点击位置换位，开赛后每人固定操作一个单位。队长选择阵容，空位由补位 AI 接手。攻入右侧球门得分，失球方重新开球。1200 步后进球多的一方获胜。

长按方向键、WASD 或触屏方向按钮可连续移动，松开停止输入。按住空格朝移动方向踢球，静止时瞄准球门。E 传给队友。

足球沿用 `soccer_engine.py` 的整数物理与 1200 步赛制，约 60 毫秒一步，球员松键后主动反向减速，仍受原始加速度限制。12 位模型使用 `soccer/bots/half2` 主程序和 10 份搭档源码；没有独立搭档的模型启动第二个主程序。另有 `template.cpp` 入门陪练。混元的主程序和搭档仅将读取 int 队内编号时的 scanf 格式由 `%lld` 改成 `%d`。对方两名球员独立运行，支持原版队友消息。

## 大厅接入

- 在大厅根目录运行 `python game-hall-community-games/build_bots.py --plugins plugin-soccer-ai`，使用 C++20 的 g++，可用 CXX 指定。随大厅镜像构建时自动执行；本机无需在玩家开局时编译。
- `seat {unit}`：调整自己的队内位置（从 0 开始）。`challenge {opponents, ally}`：队长从 roster 选择一个对手和补位程序。阵容来自服务端白名单，不接受外部程序或文件名。
- `input {direction, button}`：方向 U/D/L/R/S，按钮 main（踢球）、alt（传球）或空字符串。服务端按发送者身份取单位，保留短按并逐步重复长按。失焦、断线或暂停清除输入。
- 队长可调用 `pause {}`、`resume {}`。掉线由 AI 补位，全员离线暂停，恢复时重新同步。旁观者只读。公开比分和地图，不公开随机源、程序内部信息或待执行指令。
- 结算使用大厅胜负战绩，队员共享胜负，退出和超时弃权者不计入胜者。对局记录保存队员、阵容、地图种子、步数和比分。

## 素材与来源

[meow-ai-arena](https://github.com/chen-006/meow-ai-arena) · MIT，详见 LICENSE。角色形象设计参考：小叶子XIYZ（B 站）；美术和制作：喵了个猫了个咪了个猫。体素 GLB 和建模 JSON 见 models；头像来自同一组模型，部分使用通用代形。地图生成规则在 backend，场地、单位和动态效果在 frontend/board.ts 绘制，不依赖外部网站或本地原工程。

<details><summary>大厅图标 · 768 × 768 WebP</summary>

`frontend/assets/catalog-dark.webp` · Generate one square 1:1 opaque game hall icon, no text. Photoreal industrial design tabletop miniature, satin gunmetal bevels on a low double stepped rounded square graphite base with inset silver edge, slight top down 3/4 studio product view, camera high at 55 degrees, board turned by 20 degrees. A miniature grey inset octagonal soccer pitch with white regulation markings and two tiny goal nets. A single larger traditional black and white soccer ball resting near center. A narrow muted emerald green inlay around the field. Neutral blacks and greys dominate 85%, just one restrained accent. Premium engineered precision, soft specular highlights, realistic occlusion shadows on a seamless near-black matte backdrop to every edge, subject entirely centered within 84% of image. No characters, lettering, logos, border, glows, decorative symbols, no extraneous objects.

`frontend/assets/catalog-light.webp` · Create the matching light mode icon for this exact game. Keep the composition, camera, square framing, shapes, positions, detailing, single colorful accent and all game objects exactly the same. Swap graphite surfaces to warm porcelain ivory and pale silver, use medium-grey details for contrast, keep any black and white ball intact. Bright light grey seamless background to every edge, elegant soft daylight, occlusion shadows, photorealistic premium product render. No text, logos, or added objects.

</details>
