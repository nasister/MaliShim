package com.malishim.gs.mixin;

import com.mojang.renderpearl.backend.api.RenderPassBackend;
import net.irisshaders.iris.backend.ForwardingRenderPass;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Accessor;

@Mixin(ForwardingRenderPass.class)
public interface ForwardingRenderPassSplitAccess {
	@Accessor("delegate")
	RenderPassBackend malishim$getDelegate();
}
