// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.runtime;

import java.nio.file.Path;
import java.util.Map;
import net.wmloader.bridge.WmBridge;
import net.wmloader.profile.ResolutionReport;
import net.wmloader.profile.VersionProfile;
import net.wmloader.transform.PointIndex;
import net.wmloader.transform.WmTransformer;

/** Состояние ядра на время одного запуска игры. */
public final class WmRuntime {

    private static volatile WmRuntime instance;

    private final VersionProfile profile;
    private final ResolutionReport report;
    private final WmTransformer transformer;
    private final Path home;

    private volatile WmBridge bridge;
    private final java.util.List<String> contentProviders;

    public WmRuntime(
            VersionProfile profile,
            ResolutionReport report,
            WmTransformer transformer,
            Path home,
            java.util.List<String> contentProviders) {
        this.profile = profile;
        this.report = report;
        this.transformer = transformer;
        this.home = home;
        this.contentProviders = java.util.List.copyOf(contentProviders);
    }

    public java.util.List<String> contentProviders() {
        return contentProviders;
    }

    public static WmRuntime get() {
        return instance;
    }

    public static void install(WmRuntime runtime) {
        instance = runtime;
    }

    public VersionProfile profile() {
        return profile;
    }

    public ResolutionReport report() {
        return report;
    }

    public WmTransformer transformer() {
        return transformer;
    }

    public Path home() {
        return home;
    }

    public WmBridge bridge() {
        return bridge;
    }

    public void installBridge(WmBridge nativeBridge) {
        this.bridge = nativeBridge;
    }

    /** Краткая сводка для лога и отчёта. */
    public String describe() {
        Map<String, ResolutionReport.Status> statuses = report.statuses();
        return "профиль " + profile.id() + " (Minecraft " + profile.gameName() + ", worldVersion "
                + profile.worldVersion() + "), точек: " + statuses.size()
                + ", готово к инъекции: " + report.resolved().size()
                + ", классов в индексе: " + PointIndex.of(report.resolved().values()).classes().size()
                + ", трансформировано классов: " + transformer.transformed().size();
    }
}
