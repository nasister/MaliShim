package com.malishim.gs.mixin;

import com.mojang.renderpearl.api.buffers.GpuBuffer;
import com.mojang.renderpearl.api.buffers.GpuBufferSlice;
import com.mojang.renderpearl.backend.api.RenderPassBackend;
import com.mojang.renderpearl.frontend.FrontendRenderPass;
import net.irisshaders.iris.pipeline.IrisRenderPipeline;
import net.irisshaders.iris.pipeline.WorldRenderPass;
import net.irisshaders.iris.pipeline.transform.PatchShaderType;
import net.irisshaders.iris.vulkan.VulkanWorldCommands;
import com.malishim.gs.MaliShimSplitter;
import com.malishim.gs.MaliShimLog;
import org.spongepowered.asm.mixin.Final;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.Unique;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.Redirect;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(FrontendRenderPass.class)
public abstract class FrontendRenderPassSplitMixin {
	@Unique
	private static final long MALISHIM_INDIRECT_UNIT = MaliShimLog.UNIT;

	@Unique
	private IrisRenderPipeline malishim$lastPipeline;
	@Unique
	private boolean malishim$lastPipelineHasGs;
	@Unique
	private boolean malishim$lastPipelineValid;

	@Shadow
	@Final
	private GpuBufferSlice[] vertexBuffers;
	@Shadow
	protected GpuBuffer indexBuffer;

	@Unique
	private long malishim$used;
	@Unique
	private boolean malishim$hasWork;
	@Unique
	private boolean malishim$viewportSet;
	@Unique
	private int malishim$vx;
	@Unique
	private int malishim$vy;
	@Unique
	private int malishim$vw;
	@Unique
	private int malishim$vh;
	@Unique
	private boolean malishim$scissorSet;
	@Unique
	private int malishim$sx;
	@Unique
	private int malishim$sy;
	@Unique
	private int malishim$sw;
	@Unique
	private int malishim$sh;

	@Inject(method = "setViewport(IIII)V", at = @At("HEAD"))
	private void malishim$trackViewport(int x, int y, int width, int height, CallbackInfo ci) {
		this.malishim$viewportSet = true;
		this.malishim$vx = x;
		this.malishim$vy = y;
		this.malishim$vw = width;
		this.malishim$vh = height;
	}

	@Inject(method = "enableScissor(IIII)V", at = @At("HEAD"))
	private void malishim$trackScissor(int x, int y, int width, int height, CallbackInfo ci) {
		this.malishim$scissorSet = true;
		this.malishim$sx = x;
		this.malishim$sy = y;
		this.malishim$sw = width;
		this.malishim$sh = height;
	}

	@Inject(method = "disableScissor()V", at = @At("HEAD"))
	private void malishim$trackScissorOff(CallbackInfo ci) {
		this.malishim$scissorSet = false;
	}

	@Redirect(method = "drawIndexed(IIIII)V",
		at = @At(value = "INVOKE", target = "Lcom/mojang/renderpearl/backend/api/RenderPassBackend;drawIndexed(IIIII)V"))
	private void malishim$drawIndexed(RenderPassBackend backend, int indexCount, int instanceCount, int firstIndex,
		int vertexOffset, int firstInstance) {
		if (this.malishim$isGeometryPass(backend)) {
			long cost = (long) indexCount * Math.max(1, instanceCount);
			this.malishim$ensureBudget((WorldRenderPass) backend, cost);
			backend.drawIndexed(indexCount, instanceCount, firstIndex, vertexOffset, firstInstance);
			this.malishim$used += cost;
			this.malishim$hasWork = true;
		} else {
			backend.drawIndexed(indexCount, instanceCount, firstIndex, vertexOffset, firstInstance);
		}
	}

	@Redirect(method = "draw(IIII)V",
		at = @At(value = "INVOKE", target = "Lcom/mojang/renderpearl/backend/api/RenderPassBackend;draw(IIII)V"))
	private void malishim$draw(RenderPassBackend backend, int vertexCount, int instanceCount, int firstVertex,
		int firstInstance) {
		if (this.malishim$isGeometryPass(backend)) {
			long cost = (long) vertexCount * Math.max(1, instanceCount);
			this.malishim$ensureBudget((WorldRenderPass) backend, cost);
			backend.draw(vertexCount, instanceCount, firstVertex, firstInstance);
			this.malishim$used += cost;
			this.malishim$hasWork = true;
		} else {
			backend.draw(vertexCount, instanceCount, firstVertex, firstInstance);
		}
	}

	@Redirect(method = "drawIndexedIndirect(Lcom/mojang/renderpearl/api/buffers/GpuBufferSlice;I)V",
		at = @At(value = "INVOKE", target = "Lcom/mojang/renderpearl/backend/api/RenderPassBackend;drawIndexedIndirect(Lcom/mojang/renderpearl/api/buffers/GpuBufferSlice;I)V"))
	private void malishim$drawIndexedIndirect(RenderPassBackend backend, GpuBufferSlice commands, int count) {
		if (count <= 0 || !this.malishim$isGeometryPass(backend)) {
			backend.drawIndexedIndirect(commands, count);
			return;
		}

		long cost = (long) count * MALISHIM_INDIRECT_UNIT;
		this.malishim$ensureBudget((WorldRenderPass) backend, cost);
		backend.drawIndexedIndirect(commands, count);
		this.malishim$used += cost;
		this.malishim$hasWork = true;
	}

	@Redirect(method = "drawIndirect(Lcom/mojang/renderpearl/api/buffers/GpuBufferSlice;I)V",
		at = @At(value = "INVOKE", target = "Lcom/mojang/renderpearl/backend/api/RenderPassBackend;drawIndirect(Lcom/mojang/renderpearl/api/buffers/GpuBufferSlice;I)V"))
	private void malishim$drawIndirect(RenderPassBackend backend, GpuBufferSlice commands, int count) {
		if (count <= 0 || !this.malishim$isGeometryPass(backend)) {
			backend.drawIndirect(commands, count);
			return;
		}

		long cost = (long) count * MALISHIM_INDIRECT_UNIT;
		this.malishim$ensureBudget((WorldRenderPass) backend, cost);
		backend.drawIndirect(commands, count);
		this.malishim$used += cost;
		this.malishim$hasWork = true;
	}

	@Unique
	private boolean malishim$isGeometryPass(RenderPassBackend backend) {
		if (!(backend instanceof WorldRenderPass world)) {
			return false;
		}
		WorldRenderPassSplitAccess access = (WorldRenderPassSplitAccess) world;
		if (!(access.malishim$getCommands() instanceof VulkanWorldCommands vwc) || !vwc.isOwned()) {
			return false;
		}
		IrisRenderPipeline pipeline = access.malishim$getPipeline();
		if (pipeline == null) {
			return false;
		}
		if (pipeline != this.malishim$lastPipeline || !this.malishim$lastPipelineValid) {
			this.malishim$lastPipeline = pipeline;
			this.malishim$lastPipelineHasGs = ((ExtendedShaderAccess) pipeline.shader())
				.malishim$getSources().containsKey(PatchShaderType.GEOMETRY);
			this.malishim$lastPipelineValid = true;
		}
		if (this.malishim$lastPipelineHasGs) {
			MaliShimLog.geometryDraw();
		}
		return this.malishim$lastPipelineHasGs;
	}

	@Unique
	private void malishim$ensureBudget(WorldRenderPass backend, long cost) {
		if (!this.malishim$hasWork || cost <= MaliShimLog.budgetCost() - this.malishim$used) {
			return;
		}

		if (MaliShimSplitter.split(backend, this.vertexBuffers, this.indexBuffer,
			this.malishim$viewportSet, this.malishim$vx, this.malishim$vy, this.malishim$vw, this.malishim$vh,
			this.malishim$scissorSet, this.malishim$sx, this.malishim$sy, this.malishim$sw, this.malishim$sh)) {
			this.malishim$used = 0;
			this.malishim$hasWork = false;
		}
	}
}
