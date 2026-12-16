package com.malishim.gs.mixin;

import com.mojang.renderpearl.api.commands.RenderPassDescriptor;
import net.irisshaders.iris.vulkan.VulkanBindingState;
import net.irisshaders.iris.vulkan.VulkanWorldCommands;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Accessor;

@Mixin(VulkanWorldCommands.class)
public interface VulkanWorldCommandsSplitAccess {
	@Accessor("bindings")
	VulkanBindingState malishim$getBindings();

	@Accessor("descriptor")
	RenderPassDescriptor malishim$getDescriptor();

	@Accessor("descriptor")
	void malishim$setDescriptor(RenderPassDescriptor descriptor);

	@Accessor("indexSize")
	int malishim$getIndexSize();
}
