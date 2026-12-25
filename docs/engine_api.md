# 渲染扩展 API

本文记录当前新增的渲染接口，不是所有绑定的完整清单。

## Native host

Consumers use `bedrock/engine_host.h` for framebuffer dimensions, display scale, the graphics environment and swapchain, shader descriptor selection, fullscreen, clipboard reads and quit requests. Width and height are physical pixels. Divide by the display scale for logical coordinates.

The macOS headless executable uses the same init, frame and cleanup callbacks. Its framebuffer dimensions come from the engine configuration or `ARC_WINDOW_SIZE`, with scale 1. It uses the Sokol dummy backend, Metal-format shader descriptors and the miniaudio null device. The host loop sleeps between beats, defaults to 60 Hz and accepts `ARC_HEADLESS_HZ=1..1000`. The JS frame cap still applies. The game-state snapshot exposes `headless`. A screenshot request on this host raises a script error. Fullscreen and system clipboard access also require a window.

## Host protocol failure exit

Protocol failure requests normal host shutdown after setting a nonzero exit code.
The compiled vendored `external/sokol/c/sokol_app.h` contains a local
`sapp_set_exit_code(int)` extension for macOS: Cocoa never returns from
`sapp_run`, so its termination callback preserves the status before discarding
Sokol state and exits nonzero **after** application and host cleanup. Normal
Cocoa exit remains unchanged. Returning hosts use `arc_engine_run`'s return
value; the browser uses its existing deferred shutdown callback.

2026-11-13 native validation: malformed frame receipt exited 1, normal host
quit exited 0; both joined workers and released runtime/audio resources.
Native consumer builds and the browser build passed; Windows execution was
not available. The separate upstream root `external/sokol/sokol_app.h` is not
the header used by these builds and has not received this local extension.

## 帧末资源提交

`RenderFrameCallbacks.registerAfter(callback, name)` 注册物理绘制帧的收尾函数。`render_frame` 在常规绘制回调、分阶段回调之后，且提交到 C 绘制端之前调用；分阶段因阻塞提前结束时也调用。参数为当前帧的 `dt`。

适用于多个视图共用的暂存纹理：各视图先完成修改和绘制命令提交，最后一次性上传每个脏页，遵守同一 GPU 图像每帧最多更新一次的约束。收尾函数不应再次生成需要更早阶段处理的绘制请求。异常使用既有回调日志机制记录。

## ImGui 图集图片

`imgui.draw_image(textureId, x, y, w, h, u0, v0, u1, v1, [r, g, b, a])` 向当前 ImGui 窗口的 draw list 添加图片。矩形使用 UI 坐标；UV 使用图集归一化坐标。旧九参数调用使用不透明白色，保留图片自身 alpha。可选 tint 为四个独立参数，必须全部提供、均为有限的 0–255 数值，四舍五入为 RGBA 字节并乘到源像素；部分 tint 或越界数值抛错。原纹理/UV/所有权不变。

`textureId` 必须是已经加载的有效纹理 ID。绑定先查图集页（10000+），再查 graphics 纹理池（含 staged 合成页），取 `sg_view` 并转换为 ImGui 纹理引用。尺寸必须大于零，坐标必须有限；两池均无该纹理或参数无效时抛错。接口不加载文件、不转移纹理所有权，资源仍由其来源管理。

## 业务 shader 依赖

引擎核心只包含通用 `shader_utils.glsl` 和消费者提供的 `user_fragment.glsl`。消费者的专用函数库应由自己的片段 `@include`，并在自己的构建规则中列出依赖、复制到 shader staging 目录；不得让引擎核心无条件引用某个消费者才有的文件。

## 相机缩放范围（2026-11-12）

`coord` 提供运行时缩放范围接口。`Game_State.zoom_min/zoom_max` 初值 `MIN_ZOOM_LEVEL`/`MAX_ZOOM_LEVEL`（0.03/200），`engine_main.c` 全部缩放夹取读运行时值，默认行为不变。

- `coord.set_camera_zoom_range(min, max)`：两参须为有限数且 `0 < min <= max`，否则 `JS_ThrowRangeError`；`argc < 2` 为 TypeError。设定后立即把 `zoom_level` 与 `desired_zoom_level` 各自夹进新范围（越界取边界值）。
- `coord.get_camera_zoom_range()`：返回 `{min, max}`；`ctx.gs` 未就绪抛 InternalError。
- `coord.set_camera_zoom(z)`：`z` 非有限数或越出当前 `[zoom_min, zoom_max]` → `JS_ThrowRangeError`（Fail-Fast）；调用方负责先夹。游戏侧 `game_bindings.c` 的同名实现注册在后覆盖引擎版，两处校验一致。
- 缩放平滑改 60Hz 固定步（RW `Verse/Gen.cs` `FixedTimeStepUpdate` 同法）：帧 dt（已被 `MIN_FRAME_TIME` 封顶）累加进 buffer，每整步执行一次 `zoom += (desired-zoom)*ZOOM_TIGHTNESS`，相机控制被屏蔽时不累加不步进；到位时间与帧率无关。键盘 `-`/`=` 缩放改按 `60*dt` 折算倍率，按住时长决定缩放量。

### 跳档缩放（2026-11-22）

- `engine_set_zoom_pixel_step(pixels)`（`engine_asset.h`，写 `Game_State.zoom_pixel_step`，初值 0=平滑缩放）：`pixels` > 0 时缩放不再走 60Hz 平滑。滚轮和按键照旧连续推动 `desired_zoom_level`；`zoom_level` 直接取最近的一档，每档使一个世界单位占 `pixels` 帧缓冲像素的整数倍（档距 = `pixels * 2 * base_ortho / 帧缓冲高`），并夹在 `[zoom_min, zoom_max]` 内。
- 一档至少停留 `ZOOM_STEP_HOLD`（0.1 秒）；期间的输入累积，到时一次跳到位。
- 脚本用 `coord.set_camera_zoom` 设的值原样保留，直到下一次缩放输入才归档。相机控制被屏蔽时整块不执行。

### 朝鼠标缩放（2026-11-12，frame_cap_camera_zoom 役3）

- `coord.set_zoom_to_cursor(on)`：参数须为严格布尔，否则 `JS_ThrowTypeError`；写 `Game_State.zoom_to_cursor`（初值 0=关），`ctx.gs` 未就绪时静默不写。对齐 RW `Verse/CameraDriver.cs` `ZoomToMouse`。
- 开启且本帧 `zoom_level` 实际变化、且 `camera_wheel_blocked` 未置位时（相机 controls 被屏蔽时整块本就不执行），引擎在固定步/夹取之后做锚定：用当前（旧）ortho 经 `camera_screen_to_world_ground` 求光标处地面世界点 P0，临时 `camera_set_ortho_size` 为新 ortho（置 `matrices_dirty`，取 VP 即重算）求 P1，`cam_pos.x/z += P0-P1`（只动 x/z，y 不动），随后恢复旧 ortho——下一帧开头按新 zoom 重设，本帧渲染取景一致；`cam_pos` 经 `ctx.gs` 下一帧 `camera_set_position` 生效，消费者侧 JS 平移/界内夹取照常在其后执行。
- `camera_screen_to_world_ground(cam, sx, sy, win_w, win_h, *out_x, *out_z)`：屏幕像素→y=0 地面世界点的内部 helper，`coord.screen_to_world` 绑定与锚定路径共用同一反投影数学（NDC→VP 逆矩阵→近/远射线→y=0 平面交点）。

## 帧率上限（2026-11-12，frame_cap_camera_zoom 役5）

- `Engine_Config.frame_cap_fps`（int，默认 0=不限）：JS 渲染帧签发限速——`js_runtime_render` 每引擎帧至多向 render service 签发一个 `frame` 请求，签发间隔不少于 `1/cap`（`engine_frame_rate_allow`，时基 `clock_gettime(CLOCK_MONOTONIC)`）。引擎帧回调本身不降速：输入/相机/音频照常跑满，cap 只压呈现帧率；签发被跳过的引擎帧下一帧重试，自然量化到引擎帧周期。0 保持改动前行为；`__EMSCRIPTEN__` 同样生效（rAF 只管唤醒）。实测语义：帧工作已超 `1/cap` 时不追帧，实际帧率=工作帧率；帧工作低于 cap 时呈现帧率被钉在 cap。
- 环境变量 `ARC_FRAME_CAP=N`：启动时解析，存在即覆盖 config；须为非负整数（`strtol` 全串校验，0=不限），非法值 `fprintf(stderr)+exit(1)` fatal。cap 低于 sim 所需帧率时 tick 照常按真实 dt 跑（`MIN_FRAME_TIME` 封顶），只是帧率被压低。
- `game.set_frame_cap(fps)`：整数 ≥0（`isfinite && v==floor(v) && 0<=v<=1000000`），否则 `JS_ThrowRangeError`；`argc<1` TypeError。只改 setting。
- `game.get_frame_cap()` → `{setting, effective, env_override}`：setting=配置+运行时值；env_override=ARC_FRAME_CAP 值，未设置为 `null`；effective=env 在场时跟随 env 否则 setting。
- 启动日志 `[engine] frame_cap: effective=N source=config|env ARC_FRAME_CAP|none`。

## 验证记录（2026-09-10）

两个现有原生消费者使用同一引擎工作目录，clean 后 make 均退出0。主消费者8项金图图差通过；多视图冷读档、编成预览和实际图集物品图标均运行验证。旧诊断场景既存的素材缺失不属于本接口的通过范围，具体记录在消费者计划中。

## 高 DPI 渲染（2026-10-01）

消费者可在 `Engine_Config.high_dpi` 显式启用全分辨率帧缓冲，默认 false。布局、世界屏幕投影、SDF 文本位置、OS 与注入鼠标均使用逻辑窗口单位；Sokol 帧缓冲和 ImGui 字体图集使用物理像素。现有 `game.get_state()` 增加数值 `dpi_scale`，图片预缩小目标像素可用逻辑尺寸乘该倍率。

`ARC_WINDOW_MAIN_DISPLAY` 延续既有固定物理尺寸截图约定，默认关闭高 DPI；`ARC_HIGH_DPI=0|1` 可显式覆盖，用于同屏 1x／2x 验收。其他值拒绝启动。不得把物理截图像素直接作为注入鼠标坐标。

主消费者 Mac Retina 实测逻辑 1147×720／物理 2294×1440；五档字号截图、实际进图与逻辑坐标设置按钮点击、2x UI 探针通过。1x 全金图 9/10，旧侧栏差异仍为 3.547，未重立基线。另一个消费者以此引擎构建失败：其 Makefile 缺 jtask/compat 头路径，补 CLI 路径后其 main.c 仍使用本次改动前已不存在的 startup_ambiance_event 字段；未修改该消费者。Windows／WASM 未实测。

## 静态半透明 splat

静态点的密度处于开区间 `(0, 1)` 时，引擎按深度排序并绘入独立的预乘颜色层。它测试不透明场景的硬件深度，日照投影、网格法线标签、归一化深度和材质缓冲仍由不透明通道提供。静态分块每一级都有独立的半透明段。合并使用平均密度和原始协方差矩；平均密度不足以保持叠加不透明度的组保留各行。

`Splat_View.soft` 为实心 Gaussian 开启软透明度曲线。`footprint` 对静态半透明点用四个四分之一像素偏移积分。`soft_min_sigma`、`soft_max_sigma` 的单位是美术像素，零值关闭相应界限。静态行第 16 个浮点数可存储加一的八面体 UNORM8 法线编码，用于贴面深度和日照。未提供法线时沿用点中心深度。 贴面的共面测试容许两个浮点深度刻度的舍入差。启用日照后，指定色阶编号的半透明笔触在底面和笔触两种受光颜色间做世界锚定的有序抖色。

`splat_stats()` 返回美术格半透明行数 `translucent_drawn` 和启用标记 `translucent_active`。硬件深度、归一化深度附件、网格标签、材质号各有 `SPLAT_SHOW_*_BITS` 诊断视图。每个美术像素至少占两个物理像素时，相邻两列的红绿通道编码四个字节。

## splat 着色器扩展点（2026-12-11）

`src/shader/splat.glsl` 在开头 `@include splat_user.glsl`，各阶段在固定位置调用其中的钩子。引擎仓自带的 `splat_user.glsl` 是空实现：每个钩子原样返回引擎算好的结果。使用方在自己仓里放一份同名文件，构建时把它和引擎的 `splat.glsl` 拷到同一个暂存目录，对暂存目录里的 `splat.glsl` 跑 sokol-shdc。引擎源码树不被构建修改。

钩子可以直接读所在阶段的 uniform、纹理、输入和辅助函数，它们都声明在 `@include_block` 之前。

| 代码块 | 所在阶段 | 钩子 | 作用 |
|---|---|---|---|
| `splat_user_resolve` | 光照合成（`fs_resolve_post`、`fs_resolve_layer_post`） | `splat_user_dither` | 某材质类别吃多少调色板抖动和成品抖动 |
| | | `splat_user_sun_share` | 阳光到达像素的份额（投影之后还要扣掉什么） |
| | | `splat_user_light_level` | 像素的受光强度 |
| | | `splat_user_surface` | 替换受光后的表面颜色；返回 true 则不加引擎的表面颗粒 |
| | | `splat_user_cover` | 表面颗粒之后的覆盖效果 |
| | | `splat_user_grade` | 最终调色；返回 false 则用引擎的天色染色加局部灯光 |
| | | `splat_user_look_nearest_ramp` | look 成像下，某个没有指名色带的材质类别是否按最近的色带取阶 |
| `splat_user_artmesh_vs` | 网格顶点 | `splat_user_mesh_vertex` | 标签 248 到 254 的顶点：颜色、贴图坐标、材质类别、面光 |
| `splat_user_artmesh_fs` | 网格片元 | `splat_user_mesh_texel` | 采样贴图的片元的颜色 |
| `splat_user_artsurface_vs` | 表面顶点 | `splat_user_surface_material` | 某表面种类的材质类别 |
| `splat_user_artsurface_fs` | 表面片元 | `splat_user_surface_colour` | 某表面种类的颜色（图案） |

材质类别、网格标签范围和引擎自己处理的表面种类是 `splat.glsl` 里 `@block splat_material` 的具名常量。使用方类别 A 到 D 在引擎里都按普通材质受光，各自代表什么由使用方的钩子决定。

使用方数据（引擎只负责送到着色器，不解释含义）：

- `Splat_View.user[2]`：每帧随视图设置，着色器里是 `scene.x`、`scene.y`。
- `Splat_Post.user[2]`：`splat_configure_post` 时设置，着色器里是 `grain.z`、`grain.w`。
- 环境场：`splat_env_channel(channel, values, width, height)` 写 0 到 2 号通道，每个地面格一个字节；着色器里是贴图 `u_env`，辅助函数 `sampleEnvField(xz)` 做双线性采样。使用方的钩子不采样它时，sokol-shdc 会把这张贴图从着色器里删掉，引擎随之不再绑定。
- 表面顶点的 `material` 四个字节：第 0 个是表面种类（14、15 由引擎处理），其余三个留给使用方。

`Splat_View` 的 `sky_phase`、`night`、`sky_tint` 仍由引擎解释：太阳在一天里的位置、夜间向天色靠拢的程度、天色。

## 网格画到使用方的离屏图（2026-12-11）

`src/bedrock/splat/artmesh.h` 的 `artmesh_picture_*`：把一组网格单独画进使用方给的 RGBA8 离屏图，用的是世界里关闭光照合成时的那套网格着色器。使用方只提供颜色图、网格和相机，深度附件、管线、采样器由引擎管。使用方不需要包含引擎生成的 `splat_shader.h`。

- `artmesh_picture_create(colour, width, height)`：颜色图归使用方。
- `artmesh_picture_albedo`：可选贴图，未设置时为白色。
- `artmesh_picture_meshes(vertices, counts, instances, parts)`：一条三角形列表分成若干段，第 i 段用第 i 个实例。
- `artmesh_picture_draw(view, cam, dep, zr)`：清成透明后画一遍，在任何渲染通道之外调用。
- `artmesh_picture_destroy`。

## splat 的 look：用数据描述的第二种成像（2026-12-14）

`splat_set_look(const Splat_Look *)` 给光照合成换一种收尾方式，`NULL` 回到原来的。需要先 `splat_configure_post` 和 `splat_enable_sun`。和 `Splat_Post` 不同，它每帧都可以重设（渲染线程），使用方可以边看边调。

设了 look 之后，美术格的画面按下面的顺序成像，只读美术格那一遍，2 倍采样格和半透明层不参与：

1. 受光量 = 常量 + 朝上分量 + 直射（经 `splat_user_sun_share`），就近取 `band[5]` 里的一档，再乘表面颜色和冷暖平衡。
2. 描边：比后面的像素近出 `ink_depth` 以上的是外轮廓，和左、上邻居的法线夹角余弦低于 `ink_normal` 的是折线，各乘一个系数；`contact` 大于 0 时加接触压暗。
3. 材质类别是 `SPLAT_MATERIAL_RAMP_FIRST + r` 的表面，取色带表第 r 行里最近的一阶（OKLab）。色带表由 `splat_set_look_ramps(rgba, ramps, steps)` 给，最多 64 行、每行最多 8 阶。其他类别先问使用方的钩子 `splat_user_look_nearest_ramp(material)`（`splat_user_resolve` 块，引擎自带的实现返回 false）：返回 true 的，在全部色带里找与表面颜色（受光之前）最近的那一阶，用它所在的那条色带，再对受光、描边之后的颜色取这条色带里最近的一阶；这样的表面没有图案和板缝。返回 false 的保留第 1、2 步的结果。
4. 之后再乘整体色调、加局部灯光、加低处雾和远处雾（有序抖动分档）。远处雾从视深 `haze_start` 起，过渡距离是 max(`haze_far` × 视野高度, `haze_far_min`)；`haze_far_min` 为 0 时只按视野高度算。

look 还可以带自己的光：`light_dir` 不全为 0 时直射光方向固定、强度不随时辰变（要求从上方来）；`skew` 按法线朝向加减受光量；`well_*` 描述井光，即沿一个方向每隔 `well_period` 一条直射光带，带外的直射光减弱、取色之后的色调偏向 `well_shade`。`splat_set_look_materials` 给每条色带四个字节的参数，第一个是地面板块的边长：非 0 的材质在取色之后画一美术像素宽的板缝、板与板的明度差和散点（`joint_dark`、`slab_vary`、`fleck`）。参数放在色带图的最后一列，所以色带最多 7 阶。

水面：`water_ramp` 不小于 0 时，海平面（`sea_level`）以上没有东西的像素画成那个高度上的水面，颜色取该色带的五阶（深水、浅水、近岸、白沫、岸下亮边），带漂移的色块和屏幕上大小不变的短波纹。`splat_set_look_water` 给岸线图（每个纹素两个字节：到最近岸线的距离、是否无水），不给时到处是开阔水面。水面的分档阈值和波纹尺寸写在着色器里，不是参数。

点光：`splat_set_look_lamps` 给最多 24 盏（位置加照程，照程为负的用冷色），取色之后按 `lamp` 增益叠加，`lamp_ceiling` 以上不受照。光照场（`splat_set_lights`）里的灯在 look 下有两种画法，由 `lamp_field_reach` 选：0 是和没有 look 时一样按各自的颜色、衰减和闪烁叠加；大于 0 时每盏灯改按 look 的点光算（高度 `lamp_field_height`，照程 = 灯的半径 × `lamp_field_reach`，颜色取 look 的暖色，灯色蓝大于红的取冷色，乘灯的增益，不闪烁），仍然只照光照场里列了这盏灯的格子，所以使用方算好的遮挡照旧生效。井光带内、带外的色调分别是 `well_glow`、`well_shade`，`well_water` 是水面吃多少这个色调。

图案：`splat_set_look_patterns` 给一组方形灰度图（128 = 不变，每差 1 是亮或暗一阶），材质参数的第二、三个字节点名用哪一张和它的边长；图案在分档受光之前改表面颜色，按法线最正对的那个面铺（地面，或墙的长和高），缩小时淡出。图案和色带放在同一张图里（一个着色阶段的贴图位有限，无头后端只有 16 个）。

物件：网格实例的顶色样本的 alpha 是物件编号（0..126，255 = 没有，画法同以前）。有编号的像素按物件描边：0 号从不描边；其余的，后面的像素远出 `ink_depth` 是外轮廓，后面是另一个物件且远出 `ink_object_step` 也是外轮廓，折线只在同一个物件内部画；126 号在放大到 `figure_unit` 以内时外轮廓直接取 `figure` 这个颜色。编号写在颜色缓冲的 alpha 里（128 + 编号）。编号只在 `artmesh_object_codes(true)` 之后才写出（默认不写，alpha 恒为 1，即全部没有编号）。表面（art surface）没有实例色样本，它的编号由使用方的钩子 `splat_user_surface_object(kind, materialTag, viewNormal, worldUp)`（`splat_user_artsurface_fs` 块）给出：返回 0..126 是编号，负值是没有；`materialTag` 是这个面原始的材质字节（material.a × 255），`viewNormal` 是朝向镜头摆正后的视空间法线，`worldUp` 是世界竖直方向在视空间里的指向，所以 dot(viewNormal, worldUp) 就是这个面在世界里的朝上程度。钩子在 `artsurface_object_codes(true)` 之后才被调用；两个开关都默认关，不开的使用方（和它们的测试台）逐像素不变。

镂空：`splat_set_look_cutouts(points, count)` 每帧给最多 `SPLAT_LOOK_CUTOUTS`（8）个世界坐标点（渲染线程）。look 的 `cutout_radius` 大于 0 时，网格和表面上比某个点近出 `cutout_margin` 以上、落在以该点为中心的屏幕椭圆（半高 `cutout_radius` 个美术像素，半宽再乘 `cutout_aspect`）里的片元，按 4×4 Bayer 抖动丢弃：丢弃比例从椭圆内 `cutout_edge` 处的 `cutout_amount` 降到边缘的 0。离地不到 `cutout_floor` 的片元和物件编号等于 `cutout_keep` 的片元不丢。只作用于美术格那一遍的网格和表面，splat 和阴影图不参与；不设点或半径为 0 时逐像素不变。

收尾：成像分成两半。前一半给出分档受光、描边、落在色带上的颜色；`lone_pixels` 打开时，四邻同色而自己不同的面像素并入四邻（为此每个这样的像素要把前一半再算四次）。后一半依次是井光色调、板缝、点光、雾，再加 `halo`（周围 12 个采样点上的发光体给的晕光）和 `scatter_*`（井光在一个高度以下的空气里的散射，沿视线取 12 个点）。

留用画面（2026-12-25）：设了 look 时只画美术格，2 倍采样格、半透明层和泛光都不画，采样格的贴图也不占显存。画面所依据的东西（视图、look、几何、实例、灯光、环境场）都没变时，`splat_render_offscreen` 不重画，`splat_composite` 直接用上一帧的成品。只有水面在动时，每秒 8 次重算水面所在的矩形。splat、artmesh、artsurface 的接口自己记录变化。使用方的 `splat_set_effect_draw` 画面在视野里动着的每一帧，要调 `splat_picture_changed()`。`splat_keep_picture(false)` 关掉留用，用来查漏掉的重画。look 下的遮挡块（`splat_set_occluders`）必须在 `splat_render_offscreen` 之前设好，否则报错退出。

`Splat_Look` 的每个字段见 `src/bedrock/splat/splat.h`。不设 look 时，原来的成像逐像素不变。这条路径目前只在 macOS Metal 上看过图；HLSL 和 GLSL ES 能编译，没有实机验证。

## 测试项目 splat-neutral（2026-12-11）

`testbed/splat-neutral` 只选 core、gfx、splat 三块，用引擎自带的空 `splat_user.glsl`，场景全部在 `src/main.c` 里生成：一个 splat 球、一个 splat 方块、一个网格方盒、一块表面地面，一个太阳加一盏局部灯。`make test` 截图与 `expected/macos/scene.png` 比对，换一个太阳方位必须比对失败，并检查引擎源码和本次构建的着色器、脚本包、可执行文件里没有使用方的词。它也是"不带网格绑定能否链接"的检查：PNG 写出的实现现在只在 `bedrock/gfx/render.c` 里有一份。

## 2026-12-11 清理：接口变动与迁移

- **`Engine_Config.disable_stdin_eval`（新增）**：设为 true 后，标准输入的 `{"cmd":"eval"}` 行在 C 侧被拒绝并记一条错误日志，脚本收不到。默认 false，行为不变。
- **`Engine_Config.master_volume`（语义补全）**：0 仍表示用引擎默认值 0.25；大于 0 是指定音量；小于 0 是静音。以前没有办法配置成静音。
- **`graphics_set_compose_fx`（新增，`bindings/graphics_bindings.h`）**：`graphics.compose_layers` 的层带 `fx` 且第一个数不小于 0.5 时，把这四个数和每个像素交给使用方登记的函数。引擎里原来那套染色公式已移给使用方；带 `fx` 而没有登记函数会抛错。迁移：在 `on_init` 里登记自己的变换。
- **`graphics.create_shader`（删除）**：连同 `bedrock/gfx/generic_shader.c` 和脚本里的 `Shader` 类、`ShaderDatabase.load` 一起删除。它声明的顶点属性是旧布局，没有调用者。迁移：使用方 Makefile 的源文件清单里去掉 `generic_shader.c`。
- **`unified_mesh.mod_pack_apply`（删除）**：没有调用者。
- **`bedrock/gfx/generated_shader_hlsl5.h`（删除）**：没有任何文件包含它。
- **`on_post_mesh_render` 的调用位置**（只改了说明）：在精灵批之后、渲染队列 4000 以下的网格和实例化网格之后、4000 及以上的覆盖层之前；`engine_set_post_mesh_render_queue(rq)` 可以把它提前到队列 rq 处。

## 模块清单和模块入口表（2026-12-11）

使用方在 Makefile 里写 `ARC_MODULES := core gfx ...` 再 `include $(ENGINE_DIR)/modules.mk`，得到要编译的源文件、着色器规则、要打包的脚本目录和 `-DARC_MODULE_<名字>` 编译开关。变量和着色器规则的用法写在 `modules.mk` 开头；最小的例子是 `testbed/sprite-ui/Makefile`。

- 模块：core、gfx、sprite2d、text、imgui、input、audio、splat、anim、noise、colony、headless。选了某个模块却没选它依赖的模块，清单报错停下。
- 内核目前仍直接调用 gfx、text、imgui、input、audio 的宿主代码，所以这五个模块的宿主源文件对所有使用方都编译；选不选它们只决定脚本绑定、脚本目录和编译开关。sprite2d、splat、anim、noise、headless 不选就完全不编译。
- 模块入口表：`bedrock/engine_module.h` 的 `Arc_Module`，四个可选函数指针（初始化、关闭、注册绑定、帧开始前）。`bindings/common_bindings.h` 的 `arc_selected_modules()` 返回本次构建选中的模块的表。使用方把它填进 `Engine_Config.modules`，内核按表给每个脚本上下文装绑定，并在每个渲染帧开始前调用各模块的帧前函数。
- `Engine_Config.fixed_frame_seconds`：固定帧时钟，0 为墙钟。大于 0 时第 N 帧的 `delta_t` 等于该值，已过时间等于 N 乘以该值，着色器时间参数跟随同一个时钟。环境变量 `ARC_FIXED_FRAME_SECONDS` 覆盖配置，非法值拒绝启动。

### 迁移说明

- **脚本目录**：殖民框架脚本移到 `scripts/colony/`。`scripts/tick/*` 变为 `scripts/colony/tick/*`；`scripts/bedrock/05_current.ts`、`06_root.ts`、`07_game.ts`、`08_find.ts` 和 `scripts/render/13_camera_driver.ts` 移到 `scripts/colony/`；`IntVec3`、`CellRect` 从 `scripts/bedrock/00_types.ts` 拆到 `scripts/colony/00_cell_types.ts`。打包顺序是 bedrock、render、colony、config。用 `build_game_service.sh.template` 的使用方不传 `ENGINE_SCRIPT_DIRS` 时仍打包全部目录，行为不变；按路径引用这些文件的工具要改路径。
- **帧前回调**：`Arc_Engine_State.before_render_frame_hook` 删除，改为模块入口表的帧前函数。`js_init_graphics_module` 不再自己登记贴图上传。传 `arc_register_main_js_bindings` 或 `Engine_Config.modules = arc_selected_modules()` 的使用方不用改；自己逐个调用 `js_init_*_module` 的使用方要在 `Engine_Config.modules` 里给出带 `before_frame = graphics_upload_queued_file_textures` 的条目（例子见 `testbed/mesh-anim/src/main.c`）。
- **不用清单的旧构建**：编译 `common_bindings.c` 时一个 `ARC_MODULE_*` 开关都没有，按全部模块处理。

## 二维精灵批拆出和相机自管（2026-12-11）

- `render.c` 里的二维精灵批移到 `bedrock/gfx/sprite_batch.c`，属于 sprite2d 模块：精灵图集、各层的四边形和三角形数组、它们的上传和绘制。渲染器在一帧的五个固定位置调用 `render.h` 里的 `sprite_batch_*`。没选 sprite2d 的构建改链接 `sprite_batch_none.c`：没有图集和数组，图集槽位绑一张 1×1 白图。选了 sprite2d 时一帧的绘制顺序和以前相同。
- 位图文字 `bedrock/gfx/text.c` 和 `bedrock/bridge/command_buffer.c` 靠精灵批出图，归 sprite2d。text 模块是字体管理加距离场文字。`get_sprite_size`、`get_sprite_center_mass` 的实现移到 `sprite_batch.c`，声明位置不变。
- `Engine_Config.consumer_camera`：为 true 时内核不做内置相机控制，也不再每帧用自己的状态改写主相机的正交尺寸、宽高比、位置和朝向。自己算视图和投影矩阵的使用方设它。默认 false，行为不变。

### 迁移说明

- 用 `modules.mk` 的使用方：源文件清单自动跟上。自己写着色器头文件依赖的，要给 `bedrock/gfx/sprite_batch.o` 加上对 `generated_shader.h` 的依赖（或直接用 `ARC_SHADER_USERS_generated`）。
- 手写源文件清单的使用方：在 `draw.c` 旁边加上 `bedrock/gfx/sprite_batch.c`。

## 三维场景模块 scene3d（2026-12-11）

可选模块，依赖 gfx，和二维精灵、splat 并列。接口在 `bedrock/scene3d/scene3d.h`，脚本侧是 `globalThis.scene3d`。世界坐标右手系，y 向上。

- 内容：透视相机、深度、背面剔除、一盏方向光加一张 2048 的阴影图（3×3 柔化）、按包围球做的视锥剔除、每帧上传的实例缓冲。现在只画方块，上限 `SCENE3D_MAX_BOXES`（131072）。
- 接入：使用方在 `ARC_MODULES` 里选 scene3d，设 `Engine_Config.consumer_camera = true`，并把两个帧钩子接上：`.on_pre_pass_render = scene3d_prepare`（剔除、上传、阴影通道），`.on_post_mesh_render = scene3d_draw`（交换链通道里的受光绘制）。模块的初始化和关闭由模块入口表做，所以要传 `Engine_Config.modules`。
- 脚本接口：`scene3d.set_camera(eyeX, eyeY, eyeZ, targetX, targetY, targetZ, [fovY 度, near, far])`、`scene3d.set_sun(dirX, dirY, dirZ, r, g, b, ambient)`（方向指向太阳）、`scene3d.set_shadow_range(半边长)`（阴影覆盖相机目标点周围的正方形，0 关闭）、`scene3d.set_boxes(Float32Array, count)`（每个方块 `scene3d.BOX_FLOATS` 个浮点数：中心、半边长、四元数 xyzw、颜色 rgba；整体替换场景）、`scene3d.stats()`。设置函数可在任意线程调用，下一次 `scene3d_prepare` 起生效。
- 实测（`testbed/scene3d`，`make test-stress`，本机 Metal，1280×720）：十万个方块全部在视野内，帧间隔 8.34 毫秒（屏幕刷新率封顶），模块每帧 CPU 时间 2.44 毫秒。
- 还没做：方块以外的网格和多种顶点格式、管线缓存键扩展、离屏目标、多级阴影。阴影图的坐标换算按 Metal 和 D3D 写，GL 没试。

## 物理模块 physics（2026-12-11）

可选模块，只依赖 core（无窗口也能用），封装 Jolt（`external/JoltPhysics` 子模块，v5.7.0）。接口在 `bedrock/physics/physics.h`，脚本侧是 `globalThis.physics`。一个进程一个世界；坐标右手系，y 向上，单位米；四元数 xyzw。

- 固定步长：时间只按 `PHYSICS_STEP_SECONDS`（1/60 秒）整步推进。`physics_update(秒, 最多几步)` 把时间加进账里，够一步就走一步。同样的调用、同样的顺序，结果相同。
- 刚体：`physics_add_box`（固定或可动的方块）、`physics_remove_body`、设置和读取位姿、设速度、加冲量；`physics_get_transforms` 一次读一批。
- 角色控制器：`physics_add_character`（直立胶囊，位置是脚底）、`physics_character_move`（想要的水平速度，起跳速度大于 0 且站在东西上时跳一次）、`physics_character_state`、`physics_character_teleport`。角色能站在刚体上，会推动可动刚体。
- `physics_character_velocity` 读角色的速度；`physics_character_set` 把角色放到指定位置并给定速度，同时重新算它和地面的接触（联机时客户端按服务器发来的状态摆放自己的角色用）。脚本侧 `physics.character_state` 多返回 `vx`、`vy`、`vz`，新增 `physics.character_set`。
- 查询：`physics_raycast` 返回命中的刚体、距离、命中点和法线。只有射线，形状查询还没做。
- `physics_state_hash`：全部刚体的位置、朝向、速度的哈希，用来比两次运行。`physics_reset` 换一个全新的世界。
- 构建：`ARC_ENGINE_PHYSICS_SOURCES` 是 Jolt 加封装的 C++17 源文件，必须整套用 `ARC_ENGINE_PHYSICS_CXXFLAGS` 编译（例子见 `testbed/physics-stack/Makefile`）。初始化和关闭由模块入口表做，要传 `Engine_Config.modules`。
- 实测（`testbed/physics-stack`，本机）：一千个可动方块叠成 40 座塔，600 步，平均每步 0.44 到 0.48 毫秒，最慢一步 1.74 毫秒；两次运行状态哈希相同。
- 只在 macOS 上编过。浏览器端没试（Jolt 要线程）。

## 固定帧时钟下的脚本时间（2026-12-11）

固定帧时钟生效时，`message.now()` 返回帧时钟的时间（微秒），不再是墙钟，所以渲染服务算给帧回调的 `dt`（毫秒）是固定步长的整数倍。倍数取决于两次脚本帧之间过了几个引擎帧，各次运行不一定相同；要逐帧可复现的使用方应当按脚本帧计数，每帧固定走一步（`engine_fixed_frame_seconds()` 给出步长）。墙钟模式行为不变。

## 不可信脚本的服务（2026-12-11）

三样东西合起来让使用方把不信任的脚本关在一个服务里。默认都不生效，现有使用方行为不变。

- `Engine_Config.service_bindings`：按服务名列出该服务能拿到的模块绑定。列进去的服务只装列出的模块（可以一个都不列），不装使用方自己的绑定，也没有 `message` 对象。没列的服务照旧装全套。需要同时传 `Engine_Config.modules`。
- `jtask.restrict(内存字节数, 执行超时毫秒)`：服务给自己设内存上限和自己的执行预算，只能调一次，之后 `jtask.memlimit` 也不能再改。受限服务超时只结束它自己，不再让宿主失败退出；没调过它的服务超时仍按全进程的 `js_exec_timeout_ms` 处理，行为不变。
- `jtask.realm_eval(源码, 名字)`：在本服务运行时的另一个全局作用域里求值，那里只有语言自带的对象，没有 `jtask`、`std` 这些。它和服务共用运行时，所以内存上限和执行预算照样管着它。

用法见 arc-yard 的 `services/yard_sandbox.js`。要点：交给不可信脚本的对象必须在新作用域里造，和外面只经字符串往来；外面的任何对象（包括抛出的错误）一旦到了脚本手里，脚本就能顺着它的构造函数拿到外面的全局。脚本里的请求会让出协程，让出不能穿过取值器、赋值器和 `forEach`、`call` 这类内置函数。

## 服务器宿主、固定步长模拟、服务名（2026-12-11）

三项都是可选的，默认值保持以前的行为。

- `Engine_Config.sim_step_seconds`：固定模拟步长，0 为不启用。启用后，宿主发给帧服务的每个帧请求带上"到期的整步数"和步长，`rt/render_service.js` 在这一帧自己的回调之前，按步数逐次调用 `SimStepCallbacks.runAll(步长)`。脚本用 `SimStepCallbacks.register(fn, 名字)` 登记模拟逻辑，它的推进速度就和帧率无关。墙钟下步数跟真实时间走（一帧最多 5 步，多的丢掉）；固定帧时钟下每个帧请求恰好 1 步，所以"第 N 步"和"第 N 个脚本帧"一一对应，可逐步复现。模拟仍在帧服务所在的线程里跑，没有搬到别的线程。
- `Engine_Config.server_mode`：服务器宿主，不初始化渲染器和音频设备，不调 `on_render_ready`，帧里的 GPU 部分跳过；帧请求照发，启动步骤、帧回调、模拟步照常工作。只能配无窗口宿主（`ARC_HEADLESS`），模块里不要选会碰 GPU 的绑定。gfx、text、imgui、input、audio 的宿主源文件仍然会编译进去，只是不初始化。
- `Engine_Config.frame_service`、`command_service`：接收帧请求和标准输入命令的服务登记时用的名字，默认 `"render"` 和 `"game"`。`message.register_service(名字, 编号)` 现在接受任意名字（最多 32 个），`message.get_service(名字)` 按名字查；以前只认 start、render、loader、game 四个。

例子：`testbed/server-headless`（服务器宿主跑一万步）。帧请求的消息由三个参数变成五个，自己实现帧服务的使用方要跟着改。

## 网络模块 net（2026-12-11）

可选模块，只依赖 core。只管连接和包，不知道包里是什么。接口在 `bedrock/net/net.h`，脚本侧是 `globalThis.net`。

- 传输目前只有 TCP。每个包前面带 4 字节长度（小端），一边发出的一个包，另一边收到的就是同一个包，顺序不变。单包上限 4 MiB：发送时超了被拒绝，收到声称超长的包就断开那个连接。
- 全部不阻塞。`net_poll`（脚本侧 `net.poll()`）把此刻能做的事都做了（接受连接、完成连接、读、写），返回发生了什么：`accept`、`connect`、`data`、`close`、`warning`。使用方自己决定多久调一次。
- `net.listen(地址, 端口)`（端口 0 表示任选一个空闲端口，用 `net.port(监听编号)` 查）、`net.connect(地址, 端口)`、`net.send(连接, 字节)`、`net.close(编号)`。编号在一次运行内不重复使用。
- 某个连接待发的字节超过 1 MiB 时报一次 `warning`，之后每翻倍再报一次；发空以后重新计。
- 现在没有单独的网络线程，也没有 UDP。Windows 和浏览器上每个调用都直接返回失败。
- 实测（`testbed/net-loopback`，本机回环）：一个监听方、两个连接方，每个连接每个方向一万个包，全部完整、原样、按顺序到达，约 5 秒。
