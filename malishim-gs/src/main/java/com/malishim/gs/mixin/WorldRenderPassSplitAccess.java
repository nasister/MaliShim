package com.malishim.gs.mixin;

import net.irisshaders.iris.backend.WorldPassCommands;
import net.irisshaders.iris.pipeline.WorldRenderPass;
import net.irisshaders.iris.pipeline.IrisRenderPipeline;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Accessor;

@Mixin(WorldRenderPass.class)
public interface WorldRenderPassSplitAccess {
	@Accessor("pipeline")
	IrisRenderPipeline malishim$getPipeline();

	@Accessor("commands")
	WorldPassCommands malishim$getCommands();
}
