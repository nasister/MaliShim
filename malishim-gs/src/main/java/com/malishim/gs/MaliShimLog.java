package com.malishim.gs;

import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

public final class MaliShimLog {
	private static final Logger LOGGER = LoggerFactory.getLogger("malishimgs");
	private static final int BUDGET = 384;
	public static final long UNIT = 4096L;
	private static final long BUDGET_COST = (long) BUDGET * UNIT;
	private static boolean geometry;
	private static boolean announced;

	private MaliShimLog() {}

	public static long budgetCost() {
		return BUDGET_COST;
	}

	public static void geometryDraw() {
		geometry = true;
	}

	public static boolean endGeometryPass() {
		if (!geometry) return false;
		geometry = false;
		return true;
	}

	public static void splitOccurred() {
		if (!announced) {
			announced = true;
			LOGGER.info("malishimgs: active, budget={}", BUDGET);
		}
	}
}
