package com.malishim.gs.mixin;

import com.mojang.renderpearl.backend.vulkan.VulkanCommandEncoder;
import com.malishim.gs.MaliShimLog;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(VulkanCommandEncoder.class)
public abstract class VulkanCommandEncoderSplitMixin {
	@Inject(method = "submitRenderPass", at = @At("RETURN"))
	private void malishim$splitAfterRenderPass(CallbackInfo ci) {
		if (MaliShimLog.endGeometryPass()) {
			((VulkanCommandEncoderInvoker) (Object) this).malishim$endCommandBuffer();
		}
	}
}
