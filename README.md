# MaliShim

FCL 驱动插件：在 `custom-driver-NS` 中充当 Vulkan HAL，转发到系统 Mali HAL；配套模组 `malishim-gs/` 用于规避 Mali-G925 的重几何着色器负载故障。

## 背景与意义

Mali-G925（PLB110 / Android 17）在单个 Primary Command Buffer 中录制重 Geometry Shader 负载时会触发内核 CS 故障 `0x58 DATA_INVALID_FAULT / 0x108`，命令提交仍返回 `VK_SUCCESS`，但渲染结果为空或损坏。

2026-12-15 的离线复现验证表明：相同负载拆到同一次 `vkQueueSubmit2` 中的多个 Primary Command Buffer 后不再触发故障，输出哈希与轻量参考一致。

本项目因此分成两部分：

- **MaliShim**：FCL 驱动插件，补齐 Mali 驱动缺失的 Vulkan 能力上报（`VK_EXT_vertex_attribute_divisor`、`vertexPipelineStoresAndAtomics`），让 FCL / Iris 能在 Mali 上正常创建实例与设备。
- **MaliShim GS**：Fabric 模组，在 RenderPearl / Iris 录制层按 render pass 边界及预算将重 GS 绘制拆分到多个 Primary Command Buffer，规避上述驱动故障，且无需修改系统驱动。

两者配合使 Minecraft Java 版（FCL + Iris 光影）可在 Mali-G925 上运行重几何着色器场景而不触发内核故障。

## 兼容处理

- `VK_EXT_vertex_attribute_divisor`：驱动仅提供 KHR 版本时，补报 EXT 扩展并将属性查询与设备创建转接为 KHR。
- `vertexPipelineStoresAndAtomics`：驱动未暴露时对上层报告为可用，创建设备时临时清零该特性位。
- 其余命令直接返回真实驱动函数指针，逐帧渲染不经过本库。

## 结构

```text
MaliShim/
├── app/
│   ├── AndroidManifest.xml
│   ├── jni/vulkan_probe.c
│   ├── java/com/malishim/MainActivity.java
│   └── res/
├── src/malishim.c
├── malishim-gs/                # 配套 Fabric 模组
├── build.ps1
└── build/                      # 构建产物
```

## 构建

```powershell
pwsh -File build.ps1
```

依赖 Android SDK（platforms / build-tools / ndk）和 JDK。SDK 默认取 `%LOCALAPPDATA%\Android\Sdk`，可用 `-SdkPath` 指定。

产物：`build/MaliShim_plugin_1.0.apk`

- 包名 `com.malishim`，versionCode `10000`，versionName `1.0`
- meta-data：`fclPlugin=true`、`driver=MaliShim 1.0`、`driver_lib=libmalishim.so`、`driver_gpu=mali`
- 原生库：`lib/arm64-v8a/libmalishim.so`、`lib/arm64-v8a/libmalishim_vkprobe.so`
- 签名 keystore：`%USERPROFILE%\.malishim\malishim.jks`
