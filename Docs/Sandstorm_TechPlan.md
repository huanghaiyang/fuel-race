# FuelRace 沙暴引擎技术调研与重构规划

> 日期：2026-12-21
> 范围：UE 5.9 C++ / RDG Compute Shader / Niagara / RVT，服务 FuelRace 西奈沙漠 10 赛段
> 目标：把现有"贴片 + 程序噪声"的沙暴特效用例升级为**物理可信、体积感强、可控且可分级**的实时沙暴系统（飞沙走石、龙卷风、地表沙粒动态堆积）。

---

## 1. 现状复盘：为什么当前实现观感不行

当前版本（`FuelSandstorm.h/.cpp`）本质是**解析风场 + 屏幕贴片 + 程序网格**：

| 模块 | 现状做法 | 主要问题 |
|---|---|---|
| 风场 | 正弦阵风 + 解析涡旋速度 | 无流体连续性、无涡量守恒，流线和粒子各自为政 |
| 飞沙 | 3000 个 ISM 面片广告牌 + 160 沙幕 | 无光照/无散射/无软深度，靠加色和透明度硬堆，近看是"白条"，远看是噪点 |
| 龙卷风 | 2 层程序圆柱网格 + 噪声材质 + 150 个 puff | 轮廓是规则圆筒/纱帘，没有涡核、没有吸卷漏斗结构、没有与地表/碎屑耦合 |
| 地表堆积 | CPU 129×129 高度场 + 整片 ProceduralMesh | 平地推沙式整张覆盖，缺少风影/背风堆积/休止角崩落/输沙守恒；网格贴图色调与地面材质对不上；相机移动靠 140m 窗口平移，驶离即丢 |
| 性能 | CPU 3.5–4ms/帧，GPU 靠 1600×900 透明叠层 | CPU 尚可，但 GPU 透明 overdraw 不受控，粒子数量/屏幕占比一上去就掉帧，且整体"像滤镜"而非天气 |

结论：**不是参数没调好，而是算法层级选低了**。需要按真实物理链路拆成"天气尺度风场 → 中尺度可压缩/不可压流 + 涡旋 → 沙粒三态输运 → 沙床高度场演化 → 体积渲染"五层，每一层选用经过论文/开源验证的方法。

---

## 2. 技术调研

### 2.1 风沙输运与沙床演化

| 来源 | 核心结论 | 对本项目的可用点 |
|---|---|---|
| Bagnold (1941)《The Physics of Blown Sand and Desert Dunes》；Tong & Huang (2012, JGR Atmospheres) | 输沙率 $q \propto u_*^3$；跃移（saltation）+ 蠕移（creep）+ 悬移（suspension）；空气相有限体积 + 粒子拉格朗日耦合，颗粒粒径均值约 295 μm、密度 2650 kg/m³、气动粗糙度 $z_0 \approx D_p/30$ | 用**摩擦速度阈值**决定起沙：$u_* = \sqrt{\tau/\rho_a}$，超过临界 $u_{*t}$ 才从沙床起沙；风力项直接写 $q \propto u_*^3$ 不必逐粒做真实空气-颗粒双向耦合 |
| Kok et al. (2012, Reports on Progress in Physics)；Durán et al. (2011) | 跃移通量、弹性反弹、飞溅夹卷（splash）决定床面响应；输沙饱和长度 $\ell_{sat}$ 导致迎风侵蚀/背风堆积滞后 | 床面变化由"输沙通量散度"驱动：$\partial h/\partial t = -\nabla\cdot \mathbf{q}$，天然产生侵蚀槽与背风堆积，而不是到处均匀加沙 |
| Werner (1995) 沙丘元胞自动机；Liu & Coulthard / Barchyn & Hugenholtz (2012) 复现；Sauermann et al. (2001) 连续沙丘模型；JFM (2004) two-species model | 经典 Werner 规则：每个格子由固定厚度 slab 堆叠；按侵蚀概率移除一块，沿下风向跳过固定步长 L，按沉积概率沉积（阴影区沉积率=1）；**背风阴影角约 15°**，超过**休止角约 30–34°**触发崩落（avalanching） | 可直接 GPU 化的轻量 CA：`erosionProb`、`hopLength`、`depositProb`、`shadowAngle=15°`、`reposeAngle≈32°`；比纯扩散方程便宜，且生成沙纹/沙丘形态自然 |
| 中科院自动化所 (2012)《Real-Time Simulation of Aeolian Sand Movement and Sand Ripple Evolution》；NSFC《Computer simulation of aeolian bedforms》 | 实时高度场更新式：$h_{new}=h_{prev}+n_d\delta-n_b\delta$；起沙数量 $n \propto u_*^2$；用跳跃长度与次流方向计算落点 | 与 GPU 高度场/RVT 方案完全兼容；可做 256×256 局部高精度沙床 |

**选型结论**：
- **起沙/输沙**：全局 2D 风场 + 对数风剖面 $u(z)=\frac{u_*}{\kappa}\ln(z/z_0)$ + Bagnold 通量 $q\propto u_*^3$（含饱和长度）；
- **沙床演化**：GPU 高度场上的**通量散度侵蚀/沉积** + **Werner 式阴影区/概率沉积** + **休止角崩落迭代**（4 邻域即可），比现在"处处加沙 + 扩散平滑"更真实且天然形成背风沙脊和风影区；
- **局部堆积**：车尾卷起的尘云、龙卷风路径的冲刷槽与外围沙堤、轮胎/车辙周边用**掩码加权**叠加。

### 2.2 实时流体模拟（用于沙尘体积感与局部风场）

| 来源 | 核心结论 | 对本项目的可用点 |
|---|---|---|
| Stam (1999) Stable Fluids；Fedkiw et al. (2001) Vorticity Confinement | 半拉格朗日平流无条件稳定；扩散隐式解；投影求无散场；涡量约束恢复数值耗散掉的湍流涡 | 标准求解器骨架：Advect → Diffuse → AddForces → Project → VorticityConfinement |
| NVIDIA GPU Gems 3 Ch.30《Real-Time Simulation and Rendering of 3D Fluids》(Green 2007) | 3D Eulerian GPU 流体（GeForce 8 时代即可实时）：3D 纹理平流、压力 Jacobi 迭代、可拓展到烟雾/粒子可视化、体积渲染；性能建议降网格/降迭代 | 证明 64³~128³ 3D 网格在桌面 GPU 上完全可行；照搬其"半分辨率 + 低迭代 + 体积光线步进"取舍 |
| GPU Gems Ch.38《Fast Fluid Dynamics Simulation on the GPU》+ Microsoft Xbox Smoke Simulation 示例 | 128³ 3D 纹理 + Compute Shader 直接操作所有 slice；渲染时沿视射线采样 3D 纹理；用 1/8 低分辨率密度体积做**空洞跳过**（acceleration） | UE5 里用 RDG Compute + 3D RenderTarget 直接复刻；1/8 宏网格跳过可把 raymarch 采样数降一半以上 |
| Cohen, Tariq, Green (I3D 2010)《Interactive Fluid-Particle Simulation using Translating Eulerian Grids》 | 欧拉网格**跟随移动物体平移**，物体移出网格的粒子无缝过渡到纯粒子运动，避免有限网格边界穿帮 | 赛车 150 km/h 移动场景的关键：模拟域锚定相机/车辆，**局部坐标（camera-relative）**渲染，规避 UE 大世界坐标 LWC 精度问题 |
| PavelDoGreat/WebGL-Fluid-Simulation（GitHub，MIT，16k+ stars）；haxiomic/GPU-Fluid-Experiments；amandaghassaei particle-grid fluid | 工业界最广泛参考的 GPU Stable Fluids 实现：advect/divergence/curl/vorticity/pressure/gradient 分 pass ping-pong；粒子被低分辨率流场带动 | 可作为 shader 结构对照；移植到 UE Compute Shader 时保留"分 pass + 双缓冲 + 低分辨率求解"原则 |
| NVIDIA smokeParticles.pdf / Wrath of Titans & Prometheus (ACM 2012) | 体积粒子阴影（半角切片、单张 2D shadow buffer）；Transmittance Function Maps 做高密度沙暴/烟尘实时预览 | 沙暴体积渲染选型：中低密度用 froxel/3D 纹理 raymarch，高密度遮挡用透射率近似，不要堆透明面片 |
| UE 5.9 Niagara Fluids 文档（Epic）；FluidNinja LIVE（Fab 商业插件，仅作架构参考） | 2D Gas 便宜适合实时；3D Gas 更真实但内存/GPU 成本高，适合英雄特效或可烘焙成序列帧/Flipbook；GPU Sim 适合 >1000 粒子，需上限与 Scalability；粒子用 depth buffer 碰撞比逐粒碰撞便宜 | UE 原生落地有两条路：① Niagara Fluids Grid3D 模板（快速但可控性/集成受限）；② 自研 RDG Compute Fluid（可控、可复现、易做质量档）。推荐 ② 做核心局部流场，Niagara GPU 做粒子与辅助发射器 |

### 2.3 龙卷风模型

| 来源 | 核心结论 | 对本项目的可用点 |
|---|---|---|
| Rankine (1891) 组合涡；Lamb–Oseen 涡 | 内区刚体旋转 $v_\theta \propto r$，外区势涡 $v_\theta \propto 1/r$；缺点：核壁速度有折点、无径向/垂直流动 | 远景/低画质龙卷风的解析速度场（最便宜）；把折点用 Lamb–Oseen 光滑化 |
| Burgers (1948)–Rott (1958) 涡；Sullivan (1959) 涡；AMS JTech (2006)《Simulated Doppler Velocity Signatures of Evolving Tornado-Like Vortices》；Wood & White (2011) | Burgers–Rott：单胞涡，流体螺旋向内并上升，切向速度光滑圆顶，核心半径由 $\nu_e$ 决定；Sullivan：双胞涡，轴心下沉、外围环状上升，更接近真实龙卷风；真实龙卷还有非轴对称、多涡、边界层 | 决定**垂直速度剖面**：加入近地吸卷（径向向内）+ 上升流 + 环境下沉补偿；比现在"纯切向 + 固定上升"更像龙卷风 |
| Chen & Gain (MIG/SIGGRAPH 2024)《TwisterForge: controllable and efficient animation of virtual tornadoes》；代码：gitlab.inria.fr/geomerix/public/twisterforge | **Core + Funnel 两层模型**：① 涡核 = 3D 涡丝（vortex filament），用 Biot–Savart 定律诱导旋转并随曲率弯曲；② 外围漏斗 = 用户给定 Stokes 流函数（stream function）剖面族，参数化径向/轴向流；在局部标架内闭式耦合；③ 地面边界 = 将涡丝对地表切平面镜像保证无穿透，自然支持起伏地形；④ 实现：GPU 粒子在流场中平流（曲率随地形对齐）；性能：**15 万粒子 <30ms/帧**（1.5k~15 万线性增长），核运动开销可忽略；缺点：不严格满足 NS 方程、核与漏斗单向耦合 | **英雄龙卷风的首选**：可美术控制（wedge 楔形 / hour-glass 沙漏形 / 绳状）、程序化生命周期（生成→成熟→消散）、可做多龙卷/水龙卷/火焰龙卷变体；与地形自然对齐正是我们 Sinai 沙丘需要的 |
| LES（Lewellen 等）数值龙卷风文献 | 大涡模拟可得到多涡结构/涡旋崩溃等真实细节，但计算量远超游戏实时预算 | 不用于运行时；仅作为离线参考或烘 VDB 时用 Houdini/EmberGen 生成 |
| Unreal Niagara Fluids 3D Gas / Heterogeneous Volume | 可模拟真实 3D 烟尘体并输出密度体积；GPU 成本高 | 可作为 TwisterForge 漏斗与尘团的**体积渲染载体**：把 GPU 粒子/流函数采样写入 3D 密度纹理，再用体积材质 raymarch |

### 2.4 渲染与地表融合

| 来源 | 要点 |
|---|---|
| UE 5.9 官方文档《Runtime Virtual Texturing》 | RVT 在 GPU 上按需缓存大区域着色数据，适合地形贴花/样条/动态叠加；材质用 `Runtime Virtual Texture Output` 写入 BaseColor/Normal/Roughness/Height/Mask，地形用 `Runtime Virtual Texture Sample` 合成。官方明确：RVT 不适合缓存时间/相机相关动态，但非常适合**动态沙粒厚度/颜色/法线**这类世界锚定的表面属性 |
| UE 5.9 官方文档《Niagara Scalability and Best Practices》《Measuring Performance in Niagara》 | GPU 模拟 >1000 粒子更优；必须设 Max Particle Count；用 Shader Complexity / Quad Overdraw 视图检查透明 overdraw；GPU 粒子碰撞优先用 depth buffer 而不是逐粒碰撞 |
| Half-angle slice / smokeParticles（NVIDIA） | 低成本的粒子体积阴影近似 |
| 现存视觉问题（本项目实拍结论） | ① 沙层/沙带与地面色相不匹配会立刻"穿帮" → 必须让沙层颜色由**底层材质/地形顶点色/RVT**决定，而非新开一张图；② 大尺度平面投影在起伏地形上会被地形切割露出硬直边 → 沉积层必须随地形贴合且以 RVT + 局部网格双层表达 |

---

## 3. 方案选型

### 3.1 候选对比

| 方案 | 组成 | 优点 | 缺点 | 结论 |
|---|---|---|---|---|
| A. 解析风场 + 粒子广告牌（现状加强版） | 噪声风 + 更多更大 billboard + 手工网格漏斗 | 最快、CPU 低 | 仍是"贴片感"，没有体积散射与涡结构，上限很低 | 只保留作为**低画质降级路径** |
| B. 全 3D Eulerian + 粒子（Niagara Fluids 或自研） | 全局 3D 网格流场 + 粒子 + 体积渲染 | 物理最完整、湍流自然 | 64³~128³×多 pass 每帧成本高；大世界移动域管理复杂；美术可控性差（龙卷形状随机） | 只用于**相机局部近场（64×32×64）**，不做全局 |
| C. 混合分层（推荐） | ① 天气尺度 2D 风场（GPU）+ 对数风剖面；② 镜头局部近场 3D Eulerian（平移域、低分辨率、涡量约束）负责翻滚尘浪；③ 龙卷风：英雄级 TwisterForge（涡丝+Stokes 流函数）+ 远景解析涡；④ GPU 高度场沙床 CA（Werner+通量散度+崩落）；⑤ 三态 GPU 粒子（跃移/悬移/砾石）+ 3D 密度纹理/半分辨率 raymarch 体积渲染；⑥ RVT+高度混合呈现沙层 | 每层用最合适算法；可控、可分级、性能预算清晰；能直接复用现有地形/赛道/RVT 管线 | 系统较多，需要严格定义层间接口（风场采样、坐标、LOD） | **采用** |

### 3.2 推荐总体架构（数据流）

```
[天气: StormParams]
   │
   ▼
1) 全局风场 (GPU 2D, 相机跟随 tile 512m, 256² RG16F)
   u* 摩擦速度 = f(风速, 地表粗糙度) → 高度剖面 u(z)=u*/κ·ln(z/z0) + 阵风噪声 + 大尺度流向图
   │                                  │
   ▼                                  ▼
2) 近场 3D 流体 (RDG compute, 64×32×64, 20Hz, 平移域)
   Advect → 涡量约束 → 浮力/重力 → 投影(Jacobi 12 次) → 地形/赛道碰撞边界
   → 输出 3D 密度/速度纹理 (RGBA16F, ~2MB)
   │
   ▼                                  ▼
3) 龙卷风
   Hero: TwisterForge 涡丝核 (Biot–Savart) + Stokes 流函数漏斗 + 地形镜像边界
         每帧 GPU 粒子 1.5–5 万写入 3D 密度/速度；输出 FunnelVel(pos,t) 给物理与粒子
   Far : Rankine/Lamb–Oseen + Sullivan 垂直剖面解析场（LOD1/2）
   │
   ▼
4) 粒子输运 (Niagara GPU / 自研 ISM+compute)
   Saltation 跃移粒: 从沙床按 u*>u*t 起沙，抛物线+反弹+风阻，落地把质量写回沙床
   Suspension 悬移尘: 跟随 3D 流场，慢速回落，屏幕占比受控
   Gravel 砾石: 近场 200–400 颗动态刚体/运动学，风推+撞击+弹跳
   │
   ▼
5) 沙床演化 (GPU heightfield 256²/ chunk, 相机周围 2–3 chunk)
   ∂h/∂t = -∇·q + 沉降；Werner 阴影区/概率沉积；>32° 休止角崩落 2–4 次迭代
   写入世界锚定 RVT (Height/BaseColor/Normal) + 近场高度贴图供位移网格/车辆物理读取
   │
   ▼
6) 渲染
   体积: 半分辨率 3D 纹理 raymarch (24–32 步, 1/8 宏网格跳空, 单次散射+环境)
   粒子: 受光软粒子 (depth fade + 正向散射 Henyey–Greenstein 近似)，按距离分三档
   地表: 地形材质采样 RVT 高度/颜色，近场叠加 1.5m 网格位移瓦片，远离 RVT 平滑过渡
```

### 3.3 关键接口约定

1. **统一采样函数**：`FSandstormField::SampleWind(WorldPos, Time) → Velocity(cm/s)`，CPU（车辆风推、石头）与 GPU（.ush 同公式实现）必须给出一致结果；以局部坐标（相对相机锚点）计算，世界坐标仅做偏移。
2. **沙床双读一写**：车辆物理只读 `HeightCm + SandDepositCm`（低频 C++ 采样缓存）；GPU 只写 RVT 与近场位移贴图，不在 CPU 回读。
3. **质量分级**（挂接现有画质档位）：
   - Low：关闭 3D 流体与体积 raymarch；2D 风场 + 2k 级受光粒子 + 解析龙卷风网格（复用 TwisterForge 简化流函数）+ 低分辨率沙床（128²）。
   - Med：48×24×48 3D 流体 @15Hz + 6 万粒子 + 半分辨率 raymarch（16 步）+ 256² 沙床。
   - High/Ultra：64×32×64 或 96³ @20Hz + 15–25 万粒子 + 28–32 步 raymarch + 英雄龙卷风双体积层 + 崩落/阴影全开。
4. **控制台参数**（全部可调可关，接入现有设置菜单）：
   `r.Sandstorm.Enabled`、`r.Sandstorm.Quality`、`r.Sandstorm.Particles`、`r.Sandstorm.Fluid3D`、`r.Sandstorm.Volumetric`、`r.Sandstorm.TornadoDetail`、`r.Sandstorm.SandAccum`、`r.Sandstorm.AccumRate`。

---

## 4. 各模块详细设计

### 4.1 风场（2D GPU + 解析剖面）
- 网格：相机跟随 512m×512m tile，256²，RG16F（风速）；双缓冲 ping-pong；世界锚定偏移保证移动时不"滑步"。
- 构造：基础风 `BaseWind(t)`（现有阵风/风向图升级为 curl-noise 驱动的流函数）+ 局部涡旋注入（龙卷风吸卷）+ 地形遮挡项（用已有 SinaiHeight 纹理采样估算风速衰减与绕流）。
- 摩擦速度：$u_* = \sqrt{\tau/\rho_a}$，由地表类型（沙地/砾石/公路/盐碱）查粗糙度 $z_0$ 与阻力系数；Bagnold 通量 $q = C\frac{\rho_a}{g}u_*^3$。
- 供所有下游读取（CPU 车辆风推、GPU 粒子、沙床演化）。

### 4.2 近场 3D 流体（RDG Compute）
- 目标不是模拟整个沙漠，而是给镜头附近 64×32×64 格（每格 ~1.5m，覆盖 ~96m×48m×96m）提供**翻涌尘浪**的流场与密度。
- 求解：半拉格朗日平流（BFECC/MacCormack 限幅）→ 涡量约束（$\mathbf{f}=\varepsilon\,h\,\mathbf{N}\times\boldsymbol{\omega}$）→ 重力/浮力 → 压力 Jacobi 12–16 次 → 速度投影；20Hz 固定步长（0.05s），中间帧用上帧流场平流粒子。
- 平移域：域中心跟随相机前方 20m，网格平移时历史场用双线性重采样偏移（Cohen 2010 的 translating grid 思路），粒子出域后转纯拉格朗日；避免相机高速行驶时边界撕裂。
- 边界：地形高度场做底部包围（3D 密度写入时低于地面清零），赛道走廊内降低起尘/密度权重，防止路面被尘浪糊住。

### 4.3 龙卷风
- **英雄级（1 个，靠近玩家/镜头）**：TwisterForge 方案
  - 涡核：3D 折线/贝塞尔涡丝（<100 段），每帧按 Biot–Savart 诱导速度 + 背景风更新形状，加地形切平面镜像满足不穿透；随时间做"触地→扩大→蛇形弯曲→消散"关键帧控制。
  - 漏斗：Stokes 流函数剖面（外圈流线与零流函数面定义漏斗外形：楔形 / 沙漏 / 绳状），保证质量守恒的径向+轴向速度；与涡核在局部标架内耦合。
  - 渲染：GPU 粒子被流函数场平流并沉降到 3D 密度纹理（或 2.5D 多层切片），体积材质 raymarch 出柔和、有旋涡纹理的沙柱；地面处额外叠加"尘裙/碎屑环"粒子（TwisterForge 论文里的粒子平流思路）。
  - 与玩法：漏斗速度场同步施加到车辆（风推+吸卷，弱化避免不可控）、可卷起近场小物体（石块/路标碎片）；E 事件可切换"沙尘暴+多龙卷"。
- **远景/低画质**：解析涡场 = Rankine/Lamb–Oseen 光滑核 + Sullivan 垂直剖面（单胞 Burgers 吸卷上升流 + 双胞补偿），配合 2 层 billboard/低模体积外壳；保证 200m–800m 仍能辨认"龙卷风"剪影，不依赖 3D 纹理。
- 方向：全部速度场函数同时输出给 GPU 与 C++（车辆/相机震动/音效参数：距离与强度）。

### 4.4 地表沙粒堆积（GPU 高度场 + RVT）
- 实现：世界锚定多 chunk（如 3×3 个 64m chunk，每 chunk 256² R32F），只保留相机周围激活集；CPU 仅保留 C++ 低分辨率缓存供物理/碰撞用（可选 0.5m 采样同步）。
- 每步（10–20Hz）：
  1. 采样 2D 风场+龙卷风速度场得局地 $u_*$；
  2. $q$ 按 Bagnold $u_*^3$ 及当地沙量、粒径饱和系数计算（上风向饱和输沙）；
  3. 计算通量散度更新高度：迎风坡/暴露处侵蚀（$-\nabla\cdot q$），风速骤降区（背风、地形凹处、车尾、龙卷风外围环）沉积；
  4. 叠加 Werner 概率沉积与 15° 阴影区掩码，获得清晰的风影边界；
  5. 休止角崩落：检查 4 邻域高差 > tan(32°)×Δx 时搬运，迭代 2–4 次（GPU 局部原子或 gather 式迭代）；
  6. 赛道走廊保护：路面内只允许薄层（≤6cm）并通过噪声生成横向沙舌，不阻断驾驶；轮胎压过的区域侵蚀还原车辙。
- 呈现：
  - 沙层厚度/颜色/法线写入 RVT（不另建整张平面网格），地形材质统一采样；
  - 相机 40m 内叠一层贴合地形的高度位移瓦片（仅视觉），远处用 RVT 法线+高度视差；
  - 贴图用已有的 4K 无缝 `T_Sinai_Grain(_N)` 或 2K/4K dune 纹理，颜色从底层地形/顶点色插值，杜绝"沙毯色差"。
  - 性能：每 chunk 更新 <0.15ms；RVT 渲染成本可忽略。

### 4.5 飞沙走石
- **跃移层（近地，0–1.2m）**：GPU 粒子，数量 5–15 万；按 `u*>u*t` 概率从沙床 vertex/spawn 列表出生，初速取风切变+升力随机，受重力+阻力+风加速，触地按休止角/反弹系数反弹并让沙床局部 -δ/+δ（可简化为只读沙床，避免 GPU 原子冲突）；用细长受光条纹材质（沿速度拉伸的 billboard 或 mesh ribbon）。
- **悬移沙幕（中空）**：由 3D 密度纹理 raymarch 负责（真正体积），配合 1–3k 大尺度轮廓粒子做中远距离补充；单次散射+偏暖沙色反照率，按透射率衰减，不再用白色加色贴片。
- **砾石层**：近场 200–400 颗，Chaos/自写运动学刚体（为性能可只做风推+地面弹跳+车身碰撞），受风、涡旋卷吸、地形与车辆碰撞；被龙卷风扫过时形成绕涡螺旋轨迹。
- **轮迹/扬尘反馈**：车轮打滑/高速行驶向 GPU 粒子系统注入扬尘爆发（复用粒子池），并可在沙床上侵蚀出浅沟。

### 4.6 渲染与合成
- **体积渲染**：用 3D 密度/速度纹理（由 3D 流体 + 龙卷风漏斗写入）做 box/视锥 raymarch，半分辨率 + TSR 上采样 + interleaved gradient noise 抖动；1/8 宏网格跳过空区；相位函数用 HG 近似（g≈0.6，前向散射），叠加高度雾统一大气透视（现有沙暴 ExponentialHeightFog 调低密度保留远景层次）。
- **粒子渲染**：受光材质（不是 unlit！），带深度淡出（软粒子）+ 距离分级；远景粒子降透明/降低数量，避免 overdraw；使用 Niagara 或 ISM 批量提交。
- **色调统一**：所有沙尘材质 BaseColor 用同一沙尘调色板参数（随风/日照/天气变化），避免"白条/白斑"；Fog、Sun、Exposure 与体积尘埃共享同一大气参数。
- **排序**：不透明地形/赛道 → 粒子（按深度排序的近场）→ 体积 raymarch（或反过来按相机位置判断），避免半透明互相穿插。

---

## 5. 性能预算（目标：当前开发机 1600×900 High 档 ≥60fps，Ultra 档 ≥45fps）

| 项目 | GPU 预算 | CPU 预算 | 备注 |
|---|---|---|---|
| 2D 风场 + 沙床更新 | 0.2 ms | 0.05 ms | 256²×多 chunk compute |
| 3D 局部流体 64×32×64 @20Hz | 0.6–1.0 ms（摊薄） | 0.1 ms | 12 次 Jacobi；可降 48×24×48 |
| 飞沙/砾石粒子模拟（15 万） | 0.8–1.5 ms | 0.2 ms | Niagara GPU / compute |
| 龙卷风 TwisterForge（3 万粒子 + 1k 段核） | 0.5–0.8 ms | 0.1 ms | 论文：15 万粒子 <30ms（老 GPU），现 GPU 余量大 |
| 体积 raymarch（半分辨率 28 步） | 1.5–2.5 ms | — | 宏网格跳空 + 半分辨率 + 上限步数 |
| 粒子渲染 overdraw | 0.8–1.2 ms | — | 受控屏幕占比；shader complexity 目标 ≤3–4 |
| RVT/沙层合成 | <0.3 ms | — | 只写局部 chunk |
| **合计** | **≈4.5–6.5 ms** | **≈0.8–1.2 ms** | 满足 60fps 的 16.6ms 帧预算；Low 档 <1.5ms |

> 备注：所有 pass 均提供 cvars 开关与质量档；采样数/分辨率随画质线性缩放；不使用逐粒 CPU 更新与逐帧大数组上传。

---

## 6. 分阶段实施计划

| 阶段 | 内容与产出 | 验收标准 | 预估 |
|---|---|---|---|
| **P0 技术验证沙盒** | 在工程内新增测试地图/AutoMode=`sandbox`：① RDG compute 2D 风场 + 256² 沙床（通量散度+Werner 崩落）② 64×32×64 3D 流体 ③ 半分辨率体积 raymarch ④ TwisterForge 流场 + 粒子平流原型 | 四个独立 demo 跑通；GPU ms 打印在预算内；截图可见明显优于现版的沙纹堆积、翻涌尘浪与漏斗形态 | 2–3 天 |
| **P1 沙床与 RVT 呈现重构** | GPU 沙床多 chunk、RVT 接入地形材质、近场位移层、赛道/车辙掩码、质量档与 CVar | 沙粒堆积贴合原地面无硬边/色差；风影与背风堆积自然；停留 30s 后沙丘形态稳定；切换画质有效；无穿帮 | 4–5 天 |
| **P2 飞沙走石重构** | GPU 多级粒子（跃移/悬移/砾石）、受光软粒子材质、扬尘事件触发、车辆风推统一采样 | 近景可见清晰受光沙流与飞石；无白斑/白条；粒子数量按档位缩放；CPU 无逐粒循环 | 3–4 天 |
| **P3 龙卷风重构** | Hero：TwisterForge 涡丝+流函数+地形镜像+GPU 粒子写 3D 密度；Far：解析组合涡 LOD；漏斗体积渲染；多龙卷/生命周期控制 | 100m 外即可辨认漏斗形体；近看有旋转沙纹、尘裙、吸卷轨迹；不再像纱帘/圆筒；与地形贴合；对车辆有可感知但不失控的风力 | 4–5 天 |
| **P4 近场 3D 流体与整体合成** | 局部 3D Eulerian 平移域、3D 密度纹理合并、云雾/雾效/曝光统一调色、天气切换淡入淡出 | 沙暴整体有层次（近尘埃→中沙幕→远沙晕）；切换天气平滑无残留；GPU/CPU 达标 | 3–4 天 |
| **P5 回归、打包、文档** | 新 `-AutoMode=storm` 截图流程、性能报告、中文/画质设置项接入、Shipping 打包、README/Docs/QA 更新与 git 提交 | 60fps 目标档位实拍达标；现有 sinai/pitch/col 回归通过；打包版可运行 | 2–3 天 |

合计约 **2.5–3 周**（单人全职投入估算，不含美术资产生成）。

---

## 7. 风险与降级预案

| 风险 | 影响 | 预案 |
|---|---|---|
| UE RDG Compute Shader + 3D RenderTarget 调试成本高 | P0/P4 延期 | 先用 Niagara Fluids Grid3D 模板验证观感，再决定是否替换为自研 compute；接口按 `FSandstormField` 抽象隔离 |
| 3D 体积 raymarch 在笔记本 GPU 上超预算 | 掉帧 | 半分辨率 + 1/8 宏网格跳空 + 上限步数 + 质量档降步数；Low 档退回 2.5D 切片/粒子尘幕 |
| 大世界坐标（LWC）导致 compute 抖动 | 沙纹闪烁/错位 | 所有模拟与体积在相机相对局部坐标系进行，仅渲染时加相机世界偏移；RVT 使用局部 chunk 锚点 |
| 沙床 GPU 更新与车辆物理不同步 | 车陷入/悬浮观感 | 车辆物理使用 C++ 低频采样（0.5m 网格 height+deposit 缓存），视觉层用 GPU 高精度；预留 ±2cm 容差 |
| 移动平移域时速度/密度场重采样失真 | 尘浪拖影或边界断层 | 平移时按亚像素偏移双线性重采样并注入背景风校正；粒子离开域后切纯拉格朗日（Cohen 2010） |
| 资源/时间不足无法完成全部 P0–P5 | 交付延期 | 优先交付 P1（沙床）+ P2（粒子）+ P3（龙卷风），P4 的近场 3D 流体可作为可选增强项（质量档 High/Ultra 才开） |
| 现有 `-AutoMode=storm` 回归被破坏 | QA 流程中断 | 保留旧 storm 模式和截图脚本作为 A/B 基线；新引擎用新 AutoMode=`storm2` 并行跑对照，稳定后替换 |

---

## 8. 参考来源

**论文 / 专业资料**
1. Stam, J. (1999). *Stable Fluids*. SIGGRAPH 1999.
2. Fedkiw, R., Stam, J., Jensen, H. (2001). *Visual Simulation of Smoke*. SIGGRAPH 2001（涡量约束）.
3. Green, S. (2007). *GPU Gems 3, Chapter 30: Real-Time Simulation and Rendering of 3D Fluids*. NVIDIA. https://developer.nvidia.com/gpugems/gpugems3/part-v-physics-simulation/chapter-30-real-time-simulation-and-rendering-3d-fluids
4. Harris, M. *GPU Gems, Chapter 38: Fast Fluid Dynamics Simulation on the GPU*. NVIDIA.
5. Cohen, J., Tariq, S., Green, S. (2010). *Interactive Fluid-Particle Simulation using Translating Eulerian Grids*. ACM I3D 2010. https://dl.acm.org/doi/pdf/10.1145/1730804.1730807
6. Microsoft Xbox GDK Sample. *Smoke Simulation*（128³ Compute Shader 3D 流体 + 1/8 宏网格跳空体积渲染）. https://learn.microsoft.com/en-us/samples/microsoft/xbox-gdk-samples/smokesimulation/
7. Bagnold, R.A. (1941). *The Physics of Blown Sand and Desert Dunes*.
8. Tong, D., Huang, N. (2012). *Numerical simulation of saltating particles in atmospheric boundary layer over flat bed and sand ripples*. JGR Atmospheres. https://agupubs.onlinelibrary.wiley.com/doi/10.1029/2011JD017424
9. Kok, J.F. et al. (2012). *The physics of wind-blown sand and dust*. Reports on Progress in Physics.
10. Werner, B.T. (1995). *Eolian dunes: computer simulations and attractor interpretation*. Geology；复现：Barchyn & Hugenholtz (2012) *A new tool for modeling dune field evolution based on an accessible, GUI version of the Werner dune model*；Liu & Coulthard (2020) Sedimentology. https://onlinelibrary.wiley.com/doi/full/10.1111/sed.12767
11. Sauermann, K., Kroy, K., Herrmann, H.J. (2001). *A continuum saltation model for sand dunes*. Physical Review E；*Computer simulation of aeolian bedforms*（NSFC）.
12. 中科院自动化所 (2012). *Real-Time Simulation of Aeolian Sand Movement and Sand Ripple Evolution: A Method Based on the Physics of Blown Sand*. http://www.nlpr.ia.ac.cn/2012papers/gjkw/gk92.pdf
13. Chen, J., Gain, J. (2024). *TwisterForge: controllable and efficient animation of virtual tornadoes*. ACM MIG 2024. https://hal.science/hal-04778664v1/file/Tornado_LR.pdf ；Slides: https://jiongchen.github.io/files/tornado-slides.pdf ；代码: https://gitlab.inria.fr/geomerix/public/twisterforge
14. *Simulated Doppler Velocity Signatures of Evolving Tornado-Like Vortices* (2006). J. Atmos. Oceanic Technol. 23(8). https://journals.ametsoc.org/view/journals/atot/23/8/jtech1903_1.xml （Rankine / Burgers–Rott / Sullivan 对比）.
15. Wood, V.T., White, L.W. (2011). *A New Parametric Model of Vortex Tangential-Wind Profiles*. J. Atmos. Sci.
16. Delalandre et al. / *Bringing Transmittance Function Maps to the Screen: Wrath of the Titans and Prometheus* (ACM 2012). https://dl.acm.org/doi/pdf/10.1145/2370919.2370932
17. NVIDIA. *Volume Rendering Techniques* (smoke particles, half-angle slicing). https://developer.download.nvidia.cn/assets/cuda/files/smokeParticles.pdf
18. Epic Games. *Runtime Virtual Texturing*（UE 5.9 文档）. https://dev.epicgames.com/documentation/zh-cn/unreal-engine/runtime-virtual-texturing-in-unreal-engine
19. Epic Games. *Niagara Fluids Reference*（UE 5.9 文档）. https://dev.epicgames.com/documentation/zh-cn/unreal-engine/niagara-fluids-reference-in-unreal-engine
20. Epic Games. *Niagara Scalability and Best Practices / Measuring Performance in Niagara*（UE 5.9 文档）.

**GitHub / 开源实现**
- PavelDoGreat/WebGL-Fluid-Simulation（MIT，GPU Stable Fluids 经典参考）：https://github.com/PavelDoGreat/WebGL-Fluid-Simulation
- haxiomic/GPU-Fluid-Experiments（WebGL GPU 流体实验）：https://github.com/haxiomic/GPU-Fluid-Experiments
- amandaghassaei shaders（particle-grid fluid simulation）：https://amandaghassaei.com/projects/shaders/
- TwisterForge 官方代码仓库：https://gitlab.inria.fr/geomerix/public/twisterforge
- Werner 沙丘 CA C 实现（duneweb / werner）：https://andersdamsgaard.com/duneweb.html （git://src.adamsgaard.dk/werner）
- FluidX3D（GPU LBM CFD，参考性能优化）：https://github.com/ProjectPhysX/FluidX3D
- FluidNinja LIVE（Fab，架构参考：2D 流体模拟 + 全局图案 + UE Volume 类型；非开源）：https://www.unrealengine.com/marketplace/en-US/product/fluidninja-live

---

## 9. 下一步

先按 **P0 技术验证沙盒** 开工：在 `D:\sgames\fuel-race` 中新增独立测试入口（不碰现有 `-AutoMode=storm`），验证四项核心技术（GPU 沙床 CA、GPU 3D 局部流体、半分辨率体积 raymarch、TwisterForge 流场粒子平流）的观感与耗时，再按 P1→P3 顺序替换现有沙暴实现。确认本规划后再开始编码，或指定优先落地阶段（如先做 P1 沙床 + P2 粒子）。
---

## 10. P0 技术验证沙盒实测记录（2026-12-21）

入口：`FuelRace.uproject -game -AutoDemo -AutoMode=sandbox`（独立于旧 `-AutoMode=9 storm` 基线），实现在 `Source/FuelRace/FuelSandbox.h/.cpp`，配套资产 `Tools/build_sandbox_assets.py`（`T_SandVolAtlas` + `M_SandVolume`）、`Tools/gen_twister_puff.py` + `Tools/build_twister_material.py`（`T_TwisterPuff` + `M_SandTwister`）。实拍目录 `Screenshots/SandboxQA/p0a…p0f2`，最终合成图 `p0f2/Sandbox_01..06.png`。调试开关：`-SbNoVol`（只显示粒子/沙床）、`-SbNoTwister`（只显示体积/沙床）、`-SbDebugTwister`（ISM 换基础材质定位几何问题）。

### 四项核心技术验证结论
| 技术 | 实现 | 实测结果 |
|---|---|---|
| GPU/CPU 沙床 CA | 256² 网格（28.125cm/格，7.2km 跨度），Bagnold 饱和通量（Cd=0.0035、u_t=30、Kq=1.55e-3）+ Werner 4 格背风遮蔽 + 通量散度 + tan33° 崩落；龙卷风核心冲刷/环带沉积源汇；道路走廊抑制、边界淡出；5Hz 步进、8Hz 上传 ProceduralMesh | 可见：路肩沙舌、沉积 mean≈4.8cm / max≈23.2cm / 冲刷≈-34cm；CPU 耗时 wind≈7.1ms + sand≈5.3ms / 步进 |
| 近场 3D 局部流体 | 32×32×16 半拉格朗日网格（120cm/180cm 格，38.4×38.4×28.8m），TwisterFlowAt 强迫 + 浮力 + 涡量约束 + 5 次 Jacobi 投影，密度平流/沉降/耗散；8 列×2 行 256×64 图集 | 10Hz 步进 CPU≈10.3ms；图集上传 dust mean≈0.099 / max≈0.52，密度场形态稳定 |
| 半分辨率体积 raymarch | `M_SandVolume`（Translucent/Unlit，Custom 节点 24 步切片图集采样，边界淡出） | 可渲染，薄雾柔和无矩形硬边；当前偏淡，正式版需提高每步密度并按 1/2 分辨率走 RDG 后合成 |
| 龙卷风流场粒子 | Rankine 切向+径向吸入+上升气流；ISM 9000 个丝带面 billboard（6 股螺旋带，Tp 参数上升、Ω=Γ/(Rw²+Rc²) 剪切自动出螺旋，廓线 Rw=R0(0.34+0.90·Tp^0.58+0.8·Tp^6)，含 lean/sway），高度 95m | 可见：从山脊后升起的沙尘柱（p0f2）；CPU 更新≈5.9ms/帧（含 9000 实例批量上传） |

### 关键排障记录
1. **沙盒整体偏移**：`AFuelSandboxActor` 必须生成在 `FVector::ZeroVector`——ProcMesh 顶点与 ISM 实例均用世界坐标，Actor 放在相机处会导致二次平移。
2. **ISM 不渲染**：运行时创建的 ISM 在 `AddInstances` 后 `Bounds` 为零被剔除，需显式 `UpdateBounds()`（仅初始化时一次，避免每帧 ~2.5ms；之后 `BatchUpdateInstancesTransforms` 会增量更新）。
3. **M_SoftSprite 在 ISM 上完全不可见（红/opacity=1 也无输出）**，而 `BasicShapeMaterial` 可见：根因是旧贴图 `T_SoftPuff` 以 sRGB 导入再直接取 R 当不透明度，35/255 经 sRGB 解码后线性仅 ≈0.017，乘 0.55 后等效透明度 ≈0.009；强行 ×12 增益会放大 8bit 量化产生块状噪点。**解法**：新建线性贴图 `T_TwisterPuff`（srgb=False，噪声扭曲径向高斯 + 边缘淡出）与专用材质 `M_SandTwister`（`Tex.R × Opacity × Gain → MP_OPACITY`，`BaseColor → Emissive`，Translucent/Unlit/TwoSided，开启 instanced/static/particle sprite usage）。
4. **取景**：漏斗高 95m 而镜头水平视场有限，锚点定在相机前方 105m、右侧 10m；更近会被山脊遮挡下半部或顶部出画。

### 性能基线（1600×900 ULTRA，1600×900 窗口）
- CPU 原型合计 ema ≈ **28–32 ms/帧**（wind≈7.0 + sand≈5.3 + fluid≈10.3 + twister≈5.9 + upload≈3.5），软件渲染回读下约 30 fps。结论与规划一致：**CPU 原型只用于算法验证，正式引擎必须搬到 GPU compute（RDG）**——沙床通量/崩落、3D 流体投影与图集写入均 embarrassingly parallel，预计整体可压到 1–2ms GPU 开销。
- 体积 raymarch 在材质内每像素 24 步，全屏 1600×900 下代价偏高，需按规划降为 1/2 分辨率单独 Pass + 双边上采样。

### P0 结论与遗留
- 四项核心技术在 UE 5.9 中全部跑通且可实拍验证；观感层面沙床/体积已可用，**龙卷风目前是“柔和沙尘柱/尘幕”形态，漏斗的螺旋丝带轮廓与底部卷尘环还不够锐利**——正式版计划：核心区加暗（自阴影近似）、丝带改用流动噪声条带贴图叠加、地面加一圈被卷起的沙粒/碎石粒子，并迁到 GPU 实例化。
- 下一步：进入 **P1**——在 `FuelRace.Build.cs` 引入 RenderCore/RHI/Renderer，把沙床 CA 与 3D 流体改写为 RDG compute shader（持久 RT 代替 CPU 图集），替换 CPU 原型后接入 `-AutoMode=storm` 正式天气链路，再做 P2 粒子 / P3 整合与画质档位（低/中/高/极致对应 ULTRA 体积开关）。

---

## 11. 龙卷风体积/颜色重构（P0 迭代，2026-12-21 下午）

问题：上一版龙卷风由 9000 个软粒子 billboard 构成，观感是“散点/爆米花尘埃”，颜色发灰发白、体积单薄，被用户判定为极不真实。

重构方案（双壳层流场漏斗网格 + 稀疏尘絮）：
1. **漏斗壳层网格（`AFuelSandboxActor::InitFunnelMesh / UpdateFunnelMesh`）**：`ProceduralMesh` 双截面——Section 0 内核心（60% 半径、暗褐色、高不透明度、密度集中在下部），Section 1 外袖层（110% 半径、日晒浅沙色、半透明）。40 环 × 36 段 × 2 壳 = 2960 顶点/帧 CPU 重建，含：
   - Rankine 廓线 `Rw(T)=R0*(0.34+0.90*T^0.58+0.8*T^6)`，`R0=1350cm`，高度 `13000cm`；
   - 与流场强迫共用的弯曲轴线 `TornadoAxisAt(T)`（顶部横向摆动约 7.6m + 呼吸摆动），保证视觉漏斗、3D 流体强迫、沙床冲刷三者轴线一致；
   - 逐顶点程序化湍流波纹（内外壳不同频率/相位，随时间旋转起伏）；
   - 逐顶点烘焙光照写入顶点色：根据世界太阳方向 `SunDir`（由镜头朝向推得，右前上方）对径向法线做 wrap 漫反射 + 边缘散射 rim，核心整体 ×0.55 模拟自阴影，色温由暗部偏冷到受光偏暖；顶点 alpha 负责自下而上的密度分布与旋转浓淡带。
2. **专用材质 `M_SandFunnelShell` + 可平铺贴图 `T_FunnelShell`**（`Tools/gen_funnel_shell_tex.py`、`Tools/build_funnel_shell_material.py`）：512² 线性 RGBA 掩码（R=竖向丝缕、G=大块浓淡、B=细颗粒；周期 value noise 两轴无缝），材质为 Translucent/Unlit/TwoSided、**仅用标准节点**（Custom 节点在 SM6 上编译失败，且 TexCoord float2 不能直接乘 VectorParameter）：UV 采用螺旋映射（核心 `u=2A+1.35T, v=2.5T`，外袖 `u=A+0.85T, v=2T`，整数 U 环绕避免接缝），每帧滚动 `ScrollU/ScrollV` 产生上升+旋转剪切；Opacity 公式 `saturate(wisp*(0.35+1.15*G)+(G-0.60)*0.5)*Opacity*Gain*VC.a`，Emissive 为 `BaseColor*VC.rgb*(0.68+0.45*B+0.22*(G-0.5))`。
3. **配色**：核心 `BaseColor=(0.44,0.30,0.18)` Gain 2.30、外袖 `(0.60,0.44,0.28)` Opacity 0.46 Gain 1.20，体积尘雾 `(0.70,0.55,0.40)` DensityScale 0.045——由灰白雾墙改为暖沙褐核心 + 日晒浅沙外袖。
4. **粒子降级为补充**：粒子从 9000 降到 4200（核心尘絮 1600 + 外袖/地面裙 2600），贴图 `T_TwisterPuff` 改为 RGBA（RGB 只做轻微受光渐变、A 为覆盖度），不透明度压低到 0.24–0.26，仅作为漏斗边缘和底部卷尘裙的柔和补充，不再主导造型。
5. **锚点自动选址**：`InitSandbox` 在视轴 -30°..+30°、72–94m 扇形内扫描候选点，要求离开道路走廊且从相机到漏斗底部（0.8m/4.2m 高）的视线无山脊遮挡，评分 `Clear - 60*|角度档| - 0.008*距离`，当前落在正前 94m、地面低 3.2m 处。

实拍：`Screenshots/SandboxQA/p0g3…p0g8`，最终 `p0g8/Sandbox_01..06.png`（p0g8：暗褐螺旋核心被浅沙色半透明尘袖包裹、自山脊后拔起并向上扩口出画，颜色与体积稳定）。
性能（1600×900 ULTRA）：twister 段（含 4200 实例 billboard 上传 + 2960 顶点壳层重建 + MID 滚动）ema ≈ 3.4–4.8ms/帧；总计约 31–33ms CPU 原型。
遗留：漏斗底部地面卷尘裙被山脊遮挡未在镜头中体现；正式版迁移到 GPU 后壳层顶点位移与粒子都转 Vertex Shader/GPU 实例化，并补充底部高亮尘环与飞沙走石。

---

## 12. 正式版落地：龙卷风旋转 + 飞沙走石 + 天气/车辆接入（最终实现）

> 实现位置：`Source/FuelRace/FuelSandbox.h/.cpp`（引擎主体 `AFuelSandboxActor`，同时服务 `-AutoMode=sandbox` 沙盒与正式天气）与 `Source/FuelRace/FuelSandstorm.h/.cpp`（`UFuelSandstormComponent` 精简为世界侧包装器，保留 `Build / UpdateEngine / GetVehicleWindAccelM / GetMetricsLine / LogMetrics / GetStormAlpha / GetActiveTornadoCount` 原接口，`AFuelWorld` 零改动接入）。

### 12.1 让龙卷风真正转起来
- **材质级高速螺旋滚动**：`M_SandFunnelShell` 的 `Gain` 实际乘在 Opacity 上（旧版按亮度调参导致有效 alpha 仅 ~0.4，是漏斗发灰发透的根因）。现核心 `BaseColor=(0.46,0.30,0.16) Opacity=1.0 Gain=2.90`、外袖 `(0.60,0.43,0.25) Opacity=0.75 Gain=1.45`。`ScrollU`：核心 `-2.6 tiles/s`、外袖 `-1.45`（方向与顶点螺旋臂一致），`ScrollV`：`-1.35 / -0.95`（向上抽吸条纹）。
- **几何级旋转**：逐顶点湍流波纹提速 2–3×（核心 `sin(3A-6.4t)…`、外袖 `sin(2A-4.2t)…`）；新增旋转螺旋臂 `Arm=0.5+0.5*sin(2A-6.2t+4T)`（核心 2 臂）/`sin(3A-4.2t+2.5T)`（外袖 3 臂），同时调制顶点 alpha（0.86±0.16 / 0.80±0.2）与明暗（核心 `0.64+0.48*Arm+0.12*Arm2`，外袖 `0.68+0.42*Arm+0.10*Arm2`）——亮/暗螺旋带以 ~1 rev/s 绕漏斗扫过。
- **粒子级旋转**：壳层角速度上限 4.5→9.5 rad/s（下限 5.2），地面卷尘裙 4.6→8.6 rad/s，外袖 0.82×；4200 粒子沿 5 条螺旋臂上升。
- **轮廓**：内核心半径 0.60→0.74、外袖 1.10→1.06（暗核心主导体积，外袖作尘晕）；顶部 alpha 渐隐拉长（核心 0.16、外袖 0.22）消除截断硬边，顶环同高收口。锚点评分改为 `min(ClearBase*2.4, ClearMid) - 55*|角度档| - 0.006*距离`（27 点视线采样），保证漏斗底部不被沙丘脊线遮挡（sandbox: score 38→203）。
- **飞沙**：`AmbientStreakISM` 1300 个速度对齐 billboard 条带（`M_SandTwister`+`T_TwisterPuff`，长 240–760cm、宽 16–54cm、`BaseColor=(0.84,0.70,0.52) Opacity=0.34 Gain=1.0`），相机锚定 72m 盒内随 `ParticleWindAt`（天气风 + 龙卷风切向/径向/上升流）平流并贴地跳跃，盒外回卷。
- **走石**：`AmbientStoneISM` 150 颗 `Sphere` + `M_SinaiGround`（`T_PH_Rubble(_N)`，Tint `(0.82,0.68,0.52)`），半径 3.5–10cm、贴地低空为主（88% <2m 高度，最大 3.4m），弹道 + 风阻 + 湍流 + 重力 + 地面弹跳摩擦 + 翻滚旋转 + 龙卷风吸附加速，盒外回卷。

### 12.2 正式天气与车辆物理接入
- `UFuelSandstormComponent::UpdateEngine` 在 `bStormActive` 时惰性 `SpawnActor<AFuelSandboxActor>` 并 `InitProduction(CamPos, CamFwd, WindCmS)`（8 步沉降避免卡顿），每帧转发 `UpdateProduction(Cam, Fwd, Wind, Fade)`；风暴结束 `StormAlpha` 指数淡出到 0.01 后销毁 actor。透明度/体积密度随 `Fade` 统一缩放（`ApplyStormFade`）。
- **风暴单元跟随**：`UpdateProdFollow` 以相机速度前馈 + 1.15/s 松弛把龙卷风保持在镜头前方约 70m、侧向 16m（迟滞上限 90m），`TornadoBaseZ` 3/s 平滑贴合 Gaea 地形高度；沙床以相机前 46m 为中心，位移 >20m 时 `RollSandTo` 滚动 256² CA 网格（保留沙丘/堆积场），并重算 121² 显示顶点的地面高度/道路掩码（道路走廊仍隐藏堆积，视觉不压赛道）；3D 流体盒 `UpdateProdFluidBox` 每帧同步 `FluidOrigin / VolumeBox / BoxMin / BoxMax`。
- **车辆受力** `GetWindAccelAt`：环境风压 `BaseWind*0.001`（约 2 m/s² 顺风推 + 0.8 横风抖振）；龙卷风 34m 半径内按 `(1-r/R)^2` 施加向心吸力 8 m/s²、切向旋卷 7 m/s²、上升升力 1.3 m/s²（高 0.8H 内衰减），总加速度上限 12 m/s²；`AFuelWorld::Tick` 原逻辑自动转发给所有 `AFuelVehicle::SetWindAccelM`。
- **画质档位**：`EffectsQuality 0..4` → 密度系数 `{0.45,0.60,0.80,1.0,1.0}`（作用于全局 Fade，等效调节粒子/壳层/体积浓度），`-StormFx=x` 可覆盖；`-SbNoVol`、`-SbNoTwister`、`-SbDebugTwister` 调试开关保留并同样作用于正式模式。
- **性能**：沙床 5→4.17Hz（0.24s）、3D 流体 10→6.67Hz（0.15s）；正式模式（1600×900、AutoMode=9、两轮实拍）实测引擎 ema ≈ **31.3ms/帧**：wind 7.2 + sand 4.5 + fluid 10.4 + twister 4.9（含壳层重建 + 4200 billboard + 1300 飞沙 + 150 走石实例上传）+ upload 4.4；`StormQA` 平均帧时 27.7ms（36.2 fps）。

### 12.3 实拍与验收
- 正式天气实拍：`Screenshots/StormQA/s1c/Storm_01..07.png`（Stationary 01–04：漏斗自山脊后升起、螺旋明暗带 + 飞沙流线 + 贴地碎石；AutoPilot 05–07：108–129 km/h 沙暴中自动驾驶，龙卷风持续保持在镜头前方，沙床滚动无穿帮，帧率稳定）。
- 沙盒对照：`Screenshots/SandboxQA/p0i3/Sandbox_01..06.png`。
- 验收口径：龙卷风在连续帧中可见快速旋转（材质横向滚动 2.2 tiles/s + 螺旋臂 6.2 rad/s + 粒子 9.5 rad/s）；飞沙/走石/沙粒堆积/车辆风压全部在正式 `Sandstorm` 天气中生效；`Build\Windows\FuelRace.exe` Shipping 包重新构建并冒烟。

### 12.4 扭曲向上旋转（2026-12-21 追加）
- **几何螺旋绳索**：`FunnelMesh` 新增 section 2/3 —— 两组各 3 根管状尘索（`RopeHelices=3 × RopeRings=56 × 9` 顶点）缠绕在漏斗外侧：内组半径 0.90R、管径 0.145R、绕轴 1.85 圈、6.6 rad/s；外组半径 1.16R、管径 0.105R、绕轴 1.20 圈、4.2 rad/s。绝对方位 `A = A0 + T·2π·Twist + t·Spin`，因此尘索同时「向上绞拧 + 绕轴旋转」，两端收尖融入主体；顶点 alpha 带 `sin(22T − 8t)` 向上行波，UV 沿绳 7 tiles 并以 `ScrollV = −3.2 / −2.4` 向上流动（`M_SandFunnelShell` 新 MID：内组暖深褐 `Gain 2.6`，外组浅沙色 `Gain 1.25`，统一纳入 `ApplyStormFade`）。
- **壳层扭转**：波纹与明暗臂相位加入高度耦合项（核心 `3A−6.4t+18T`、外袖 `2A−4.2t+14T`；`ArmPh` 核心 `14T`、外袖 `10.5T`），把竖直肋变成沿壁螺旋上行的肋；UV 剪切提高到 `u=2A+3.05T` / `A+2.15T`，`ScrollV` 提高到 `−2.15 / −1.55`（更快向上抽吸）。
- **粒子上升**：壳层核心上升速度 1820→3800cm/s、外袖 1180→2450cm/s、地面裙 260→430cm/s；5 臂/3 臂螺旋缠绕量 `Tc·8.5→Tc·14.5`、`Tc·4.4→Tc·9.2`，粒子明显沿螺旋线高速爬升。
- **轴线摆动**：`TornadoAxisAt` 低频环绕分量 170/150cm → 310/270cm（更高频扭摆），漏斗上半部出现柔和 S 形扭曲。
- **实拍**：`Screenshots/SandboxQA/p0j1/Sandbox_03/06.png`（双股尘索交叉绞拧上行）、`Screenshots/StormQA/s1d/Storm_02/05.png`（正式沙暴中螺旋带清晰、115km/h 行驶保持跟随）。
