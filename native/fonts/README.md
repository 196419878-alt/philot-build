# 字体（随源码存放）

构建时 `app/src/main/cpp/assets.cpp` 会把 `cmdysj.ttf.z` 和 `splash_*.rgba.z` 嵌进 so 并在运行时解压，缺了会编译失败。修改原始字体或启动图后需重新用 zlib（level 9）生成对应的 `.z` 文件。`glyphs.cpp` 用同一个 `cmdysj.ttf` 渲染拉丁字母、数字和所有文字；字体只有一个字重，粗体由渲染器二次描边合成。`unity.cpp` 的界面字体也使用该文件。

| 文件名 | 来源 | 协议 |
|---|---|---|
| `cmdysj.ttf` | 游戏内使用的 cmdysj 字体（思源黑体 Source Han Sans 的衍生） | 见字体自带 name 表 |

旧的 `Saira Extra Condensed`、`PhilotCJK-*.otf`、`SourceSerif4-*.ttf`、`make_cjk_subset.py` 已删除，不再参与构建。
