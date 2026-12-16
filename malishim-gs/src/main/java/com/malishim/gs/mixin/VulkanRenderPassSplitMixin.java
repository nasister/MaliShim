package com.malishim.gs.mixin;

import com.mojang.renderpearl.backend.vulkan.VulkanRenderPass;
import org.lwjgl.vulkan.VkCommandBuffer;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Mutable;
import org.spongepowered.asm.mixin.gen.Accessor;

@Mixin(VulkanRenderPass.class)
public interface VulkanRenderPassSplitMixin {
	@Mutable
	@Accessor("commandBuffer")
	void malishim$setCommandBuffer(VkCommandBuffer commandBuffer);
}
