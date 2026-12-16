# MaliShim GS

Minecraft 26.4 Fabric 模组（配合 MaliShim 使用）：在 RenderPearl / Iris Vulkan 录制层把重几何着色器（GS）负载拆分到多个 Primary Command Buffer，规避 Mali-G925 驱动的 `0x58 DATA_INVALID_FAULT / 0x108`。所有拆出的 primary 仍在同一次 `vkQueueSubmit2` 提交中。

## 结构

```text
malishim-gs/
├── build.ps1
├── dist/
│   └── malishimgs-0.3.0.jar
└── src/main/
    ├── java/com/malishim/gs/
    └── resources/
```

## 构建

```powershell
pwsh -File build.ps1
```

构建依赖放在 `%TEMP%\malishimgs_build\libs`（Minecraft / Iris / Mixin 等 jar）；输出到 `dist/`，版本号取自 `fabric.mod.json`。

## 要求

- Fabric Loader >= 0.19.0
- Iris >= 1.12.4
- Minecraft 26.4.x
- 默认拆分预算：384
