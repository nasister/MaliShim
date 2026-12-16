package com.malishim.gs.mixin;

import com.mojang.renderpearl.backend.vulkan.VulkanCommandEncoder;
import com.mojang.renderpearl.backend.vulkan.VulkanRenderPass;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Accessor;

@Mixin(VulkanCommandEncoder.class)
public interface VulkanCommandEncoderSplitAccess {
	@Accessor("currentRenderPass")
	VulkanRenderPass malishim$getCurrentRenderPass();

	@Accessor("currentRenderPass")
	void malishim$setCurrentRenderPass(VulkanRenderPass pass);

}
