package com.malishim.gs;

import com.mojang.renderpearl.api.buffers.GpuBuffer;
import com.mojang.renderpearl.api.buffers.GpuBufferSlice;
import com.mojang.renderpearl.api.commands.RenderPassDescriptor;
import com.mojang.renderpearl.api.pipeline.IndexType;
import com.mojang.renderpearl.backend.api.RenderPassBackend;
import com.mojang.renderpearl.backend.vulkan.VulkanCommandEncoder;
import com.mojang.renderpearl.backend.vulkan.VulkanRenderPass;
import net.irisshaders.iris.Iris;
import net.irisshaders.iris.backend.WorldPassCommands;
import net.irisshaders.iris.pipeline.WorldRenderPass;
import net.irisshaders.iris.vulkan.VulkanCommandBridge;
import net.irisshaders.iris.vulkan.VulkanRenderBackend;
import net.irisshaders.iris.vulkan.VulkanSynchronization;
import net.irisshaders.iris.vulkan.VulkanWorldCommands;
import com.malishim.gs.mixin.ForwardingRenderPassSplitAccess;
import com.malishim.gs.mixin.VulkanCommandEncoderInvoker;
import com.malishim.gs.mixin.VulkanCommandEncoderSplitAccess;
import com.malishim.gs.mixin.VulkanRenderPassSplitMixin;
import com.malishim.gs.mixin.VulkanWorldCommandsSplitAccess;
import com.malishim.gs.mixin.WorldRenderPassSplitAccess;
import org.lwjgl.system.MemoryStack;
import org.lwjgl.vulkan.VK10;
import org.lwjgl.vulkan.VkCommandBuffer;

import java.util.ArrayList;
import java.util.List;

public final class MaliShimSplitter {
	private MaliShimSplitter() {
	}

	public static boolean split(WorldRenderPass backend, GpuBufferSlice[] vertexBuffers, GpuBuffer indexBuffer,
		boolean viewportSet, int vx, int vy, int vw, int vh,
		boolean scissorSet, int sx, int sy, int sw, int sh) {
		WorldPassCommands commands = ((WorldRenderPassSplitAccess) backend).malishim$getCommands();
		if (!(commands instanceof VulkanWorldCommands vwc) || !vwc.isOwned()) {
			return false;
		}

		VulkanWorldCommandsSplitAccess wca = (VulkanWorldCommandsSplitAccess) vwc;
		RenderPassDescriptor descriptor = wca.malishim$getDescriptor();
		RenderPassBackend delegate = ((ForwardingRenderPassSplitAccess) vwc).malishim$getDelegate();
		if (descriptor == null || wca.malishim$getBindings() == null || !(delegate instanceof VulkanRenderPass vrp)) {
			return false;
		}

		VulkanCommandEncoder encoder = VulkanCommandBridge.encoder();
		VulkanCommandEncoderSplitAccess ea = (VulkanCommandEncoderSplitAccess) encoder;
		VulkanRenderPass savedPass = ea.malishim$getCurrentRenderPass();
		if (savedPass != vrp || descriptor.layout().subpasses().size() != 1) {
			return false;
		}
		RenderPassDescriptor loadDescriptor = toLoadDescriptor(descriptor);
		VkCommandBuffer oldCb = VulkanCommandBridge.commandBuffer();

		VK10.vkCmdEndRenderPass(oldCb);

		ea.malishim$setCurrentRenderPass(null);
		VkCommandBuffer newCb;
		try {
			((VulkanCommandEncoderInvoker) encoder).malishim$endCommandBuffer();
			newCb = VulkanCommandBridge.commandBuffer();
		} finally {
			ea.malishim$setCurrentRenderPass(savedPass);
		}
		((VulkanRenderPassSplitMixin) vrp).malishim$setCommandBuffer(newCb);

		wca.malishim$setDescriptor(loadDescriptor);
		wca.malishim$getBindings().reset();

		Iris.getRenderBackend().sync(VulkanSynchronization.GRAPHICS, VulkanSynchronization.GRAPHICS_READS,
			VulkanSynchronization.GRAPHICS_WRITES);
		try (MemoryStack stack = MemoryStack.stackPush()) {
			((VulkanRenderBackend) Iris.getRenderBackend()).getRenderPassCache().begin(newCb, stack, loadDescriptor);
		}

		if (vertexBuffers != null) {
			for (int i = 0; i < vertexBuffers.length; i++) {
				if (vertexBuffers[i] != null) {
					backend.setVertexBuffer(i, vertexBuffers[i]);
				}
			}
		}

		if (indexBuffer != null) {
			int indexSize = wca.malishim$getIndexSize();
			backend.setIndexBuffer(indexBuffer, indexSize == 4 ? IndexType.INT : IndexType.SHORT);
		}

		if (viewportSet) {
			backend.setViewport(vx, vy, vw, vh);
		} else {
			var view = descriptor.attachments().get(0).textureView();
			vrp.setViewport(0, 0, view.getWidth(0), view.getHeight(0));
		}

		if (scissorSet) {
			backend.enableScissor(sx, sy, sw, sh);
		} else {
			backend.disableScissor();
		}

		MaliShimLog.splitOccurred();
		return true;
	}

	private static RenderPassDescriptor toLoadDescriptor(RenderPassDescriptor descriptor) {
		List<RenderPassDescriptor.Attachment> current = descriptor.attachments();
		int size = current.size();
		boolean alreadyLoad = true;
		for (int i = 0; i < size; i++) {
			RenderPassDescriptor.Attachment attachment = current.get(i);
			if (!attachment.load() || attachment.clearValue() != null) {
				alreadyLoad = false;
				break;
			}
		}
		if (alreadyLoad) {
			return descriptor;
		}

		List<RenderPassDescriptor.Attachment> attachments = new ArrayList<>(size);
		for (int i = 0; i < size; i++) {
			RenderPassDescriptor.Attachment attachment = current.get(i);
			attachments.add(new RenderPassDescriptor.Attachment(attachment.textureView(), true, attachment.store(), null));
		}

		return new RenderPassDescriptor(descriptor.label(), descriptor.layout(), attachments, descriptor.renderArea());
	}
}
