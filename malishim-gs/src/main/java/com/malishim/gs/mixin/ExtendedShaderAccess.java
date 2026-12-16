package com.malishim.gs.mixin;

import java.util.Map;
import net.irisshaders.iris.pipeline.programs.ExtendedShader;
import net.irisshaders.iris.pipeline.transform.PatchShaderType;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Accessor;

@Mixin(ExtendedShader.class)
public interface ExtendedShaderAccess {
	@Accessor("sources")
	Map<PatchShaderType, String> malishim$getSources();
}
