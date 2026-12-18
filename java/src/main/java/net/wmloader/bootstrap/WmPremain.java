// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.bootstrap;

import java.io.IOException;
import java.lang.instrument.Instrumentation;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import net.wmloader.bridge.WmBridge;
import net.wmloader.profile.LoaderClassSource;
import net.wmloader.profile.PointResolver;
import net.wmloader.profile.ProfileLoader;
import net.wmloader.profile.ResolutionReport;
import net.wmloader.profile.VersionProfile;
import net.wmloader.registry.RegistryBridge;
import net.wmloader.runtime.EventBus;
import net.wmloader.runtime.Hooks;
import net.wmloader.runtime.WmLog;
import net.wmloader.runtime.WmRuntime;
import net.wmloader.transform.PointIndex;
import net.wmloader.transform.WmTransformer;

/**
 * Режим A: {@code -javaagent}. {@code premain} выполняется до загрузки главного класса игры,
 * поэтому трансформер успевает встать на все интересующие классы, а загрузчик классов остаётся
 * штатным — ни владения пакетами, ни рисков наследования и nestmates.
 *
 * Порядок: конфиг → проверка JVM → профиль → резолв по живому загрузчику → трансформер → мост.
 * Любая ошибка до {@code addTransformer} останавливает запуск с внятным сообщением: молча
 * запущенная игра без модов — худший сценарий диагностики.
 */
public final class WmPremain {

    private WmPremain() {
    }

    public static void premain(String args, Instrumentation instrumentation) {
        start("premain", instrumentation);
    }

    public static void agentmain(String args, Instrumentation instrumentation) {
        start("agentmain", instrumentation);
    }

    private static void start(String phase, Instrumentation instrumentation) {
        Path home = home();
        WmLog.bindFile(home.resolve("logs").resolve("wmloader.log"));
        java.util.concurrent.atomic.AtomicBoolean creativeCheckDone =
                new java.util.concurrent.atomic.AtomicBoolean();
        WmLog.info("WmLoader " + phase + ": home=" + home);

        try {
            int required = Integer.getInteger("wmloader.java", 0);
            checkJava(required > 0 ? required : 21);

            WmConfig config = WmConfig.load(home);
            Path profileFile = config.profileFile(home);
            if (!Files.isRegularFile(profileFile)) {
                fail("профиль версии не найден: " + profileFile
                        + " — положите профиль в каталог profiles/ или задайте profile в wmloader.json");
            }
            VersionProfile profile = ProfileLoader.load(profileFile);
            WmLog.info("профиль " + profile.id() + ": Minecraft " + profile.gameName()
                    + ", точек " + profile.points().size() + ", Java " + profile.javaMajor());

            ClassLoader gameLoader = ClassLoader.getSystemClassLoader();
            String side = resolveSide(config, profile, gameLoader);

            WmLog.info("резолв по загрузчику: " + gameLoader
                    + ", entrypoint server=" + gameLoader.getResource(
                            String.valueOf(profile.entrypoint("server")).replace('.', '/') + ".class")
                    + ", client=" + gameLoader.getResource(
                            String.valueOf(profile.entrypoint("client")).replace('.', '/') + ".class"));
            try (LoaderClassSource source = new LoaderClassSource(gameLoader)) {
                ResolutionReport report = PointResolver.resolve(
                        profile, source, side, PointIndex.supportedKinds());
                WmLog.block(report.render());

                List<String> missingRequired = report.missingRequired().stream()
                        .filter(id -> profile.point(id).failLoad())
                        .toList();
                if (!missingRequired.isEmpty()) {
                    fail("в jar нет обязательных точек: " + String.join(", ", missingRequired)
                            + " — профиль " + profile.id() + " не соответствует этой сборке игры."
                            + " Проверьте версию либо стройте новый профиль (reports/WMLO-4 §5).");
                }
                if (report.resolved().isEmpty()) {
                    fail("профиль " + profile.id() + " не дал ни одной применимой точки — трансформировать нечего");
                }

                PointIndex index = PointIndex.of(report.resolved().values());
                WmTransformer transformer = new WmTransformer(index, config.verify());
                instrumentation.addTransformer(transformer, false);
                WmLog.info("трансформер установлен: классов в индексе " + index.classes().size()
                        + ", точек " + index.size());

                WmRuntime runtime = new WmRuntime(
                        profile, report, transformer, home, config.contentProviders());
                EventBus bus = new EventBus();
                java.util.List<RegistryBridge.ModContent> providers = new java.util.ArrayList<>();
                for (String provider : config.contentProviders()) {
                    try {
                        Class<?> type = Class.forName(provider, true, ClassLoader.getSystemClassLoader());
                        providers.add((RegistryBridge.ModContent) type.getDeclaredConstructor().newInstance());
                    } catch (ReflectiveOperationException | RuntimeException e) {
                        WmLog.error("поставщик контента " + provider + " не создан: " + e, e);
                    }
                }
                java.nio.file.Path contentFile = home.resolve(config.contentFile());
                if (Files.isRegularFile(contentFile)) {
                    providers.add(new net.wmloader.registry.JsonContent(contentFile));
                }
                java.util.List<RegistryBridge.ModContent> contentProviders = java.util.List.copyOf(providers);
                RegistryBridge.install(contentProviders);

                net.wmloader.profile.ResolvedPoint registryPoint = report.resolved().get("registry.before-freeze");
                if (registryPoint != null) {
                    bus.bindEnter(registryPoint.index(), () -> {
                        RegistryBridge.run();
                        RegistryBridge.auditStates();
                    });
                }
                net.wmloader.profile.ResolvedPoint creativePoint = report.resolved().get("creative.tab-build");
                if (creativePoint != null) {
                    if (creativePoint.actualKind() == net.wmloader.profile.InjectKind.ADVICE_EXIT) {
                        bus.bindExitWithSelf(
                                creativePoint.index(), net.wmloader.registry.CreativeTabBridge::onTabBuilt);
                    } else {
                        bus.bindEnterWithSelf(
                                creativePoint.index(), net.wmloader.registry.CreativeTabBridge::onTabBuilt);
                    }
                }
                net.wmloader.bridge.WmBridge nativeBridge = attachNativeCore(runtime, config, home, bus);
                final java.util.concurrent.atomic.AtomicBoolean creativeOnce = creativeCheckDone;
                final net.wmloader.runtime.WorldSnapshot world =
                        nativeBridge != null && config.publishSnapshot()
                                ? net.wmloader.runtime.WorldSnapshot.attach(nativeBridge, side)
                                : null;
                if (nativeBridge != null) {
                    bus.bindCommands(new net.wmloader.runtime.CommandDispatcher(nativeBridge));
                }
                final net.wmloader.runtime.EventRoutes eventRoutes = net.wmloader.runtime.EventRoutes.build(
                        nativeBridge, bus, home.resolve(config.modsDir()),
                        config.events().stream()
                                .map(binding -> new net.wmloader.runtime.EventRoutes.Binding(
                                        binding.id(), binding.fqn(), binding.point()))
                                .toList(),
                        report);
                if (eventRoutes != null) {
                    eventRoutes.bind();
                }
                java.util.function.Consumer<Object> tickAction = self -> {
                    try {
                        if (config.verifyCreative() && creativeOnce.compareAndSet(false, true)) {
                            // компоненты данных связываются только после загрузки мира — ждём первый тик
                            if (net.wmloader.registry.CreativeTabBridge.smokeCheck()) {
                                net.wmloader.registry.CreativeTabBridge.verifyAndReport();
                            } else {
                                creativeOnce.set(false);
                            }
                        }
                        bus.publishTick();
                        // кадр мира собирается до pump: обработчик тика мода читает уже этот кадр
                        if (world != null) {
                            world.publish(self);
                        }
                        if (nativeBridge != null) {
                            nativeBridge.pump(config.pumpBudgetMicros());
                        }
                        bus.drainReplies(32);
                    } catch (RuntimeException e) {
                        WmLog.error("сбой тика ядра: " + e, e);
                    }
                };
                for (String id : java.util.List.of("tick.client", "tick.server")) {
                    net.wmloader.profile.ResolvedPoint tickPoint = report.resolved().get(id);
                    if (tickPoint != null) {
                        if ("this".equals(tickPoint.spec().capture())) {
                            bus.bindEnterWithSelf(tickPoint.index(), tickAction);
                        } else {
                            bus.bindEnter(tickPoint.index(), () -> tickAction.accept(null));
                        }
                    }
                }
                if (config.tickEventId() > 0) {
                    bus.bindTickEvent(config.tickEventId());
                }
                Hooks.installSink(bus);
                WmRuntime.install(runtime);
                WmLog.info(runtime.describe());
                WmLog.info("маршрутов событий: " + bus.boundPoints());
                Runtime.getRuntime().addShutdownHook(new Thread(() -> {
                    WmLog.info("снимок мира: кадров " + (world == null ? 0 : world.frames())
                            + (eventRoutes == null ? "" : ", " + eventRoutes.describe())
                            + ", итог: трансформировано классов " + transformer.transformed().size()
                            + " " + transformer.transformed()
                            + ", срабатываний advice " + net.wmloader.runtime.Hooks.total()
                            + "; шина: " + bus.stats()
                            + (runtime.bridge() == null ? "" : "; ядро: " + runtime.bridge().describe())
                            + (transformer.failedClasses().isEmpty()
                                    ? ""
                                    : ", провалов трансформации " + transformer.failedClasses()));
                }, "wmloader-summary"));
            }
        } catch (RuntimeException | IOException e) {
            WmLog.error("запуск ядра не удался: " + e.getMessage(), e);
            throw new IllegalStateException("WmLoader: " + e.getMessage(), e);
        }
    }

    /**
     * Сторона определяется по фактической команде запуска: в объединённом jar есть и клиент,
     * и сервер, поэтому наличие класса ничего не говорит, а {@code sun.java.command} — говорит.
     */
    private static String resolveSide(WmConfig config, VersionProfile profile, ClassLoader loader) {
        if (!"auto".equals(config.side())) {
            return config.side();
        }
        String command = System.getProperty("sun.java.command", "");
        String serverMain = profile.entrypoint("server");
        String clientMain = profile.entrypoint("client");
        if (serverMain != null && command.contains(serverMain)) {
            return "server";
        }
        if (clientMain != null && command.contains(clientMain)) {
            return "client";
        }
        String clientResource = clientMain == null ? null : clientMain.replace('.', '/') + ".class";
        boolean client = clientResource != null && loader.getResource(clientResource) != null
                && !command.contains("server");
        WmLog.warn("сторона не определена по команде '" + command + "' — считаю " + (client ? "client" : "server"));
        return client ? "client" : "server";
    }

    private static WmBridge attachNativeCore(WmRuntime runtime, WmConfig config, Path home, EventBus bus) {
        Path lib = config.nativeLibrary(home);
        if (!Files.isRegularFile(lib)) {
            WmLog.warn("нативное ядро не найдено: " + lib
                    + " — Java-часть работает в режиме проверки (advice работает, события в натив не уходят)");
            return null;
        }
        try {
            WmBridge bridge = WmBridge.open(lib);
            WmLog.info("нативное ядро подключено: " + bridge.describe());
            bridge.createRing(-1);
            bus.bindBridge(bridge);
            runtime.installBridge(bridge);

            int flags = WmBridge.LOAD_VERIFY | (config.loadBuild() ? WmBridge.LOAD_BUILD : 0);
            Path modsDir = home.resolve(config.modsDir());
            int status = bridge.loadAll(modsDir, flags);
            if (status != WmBridge.OK) {
                WmLog.error("wml_load_all(" + modsDir + "): " + status + " (" + bridge.lastErrorText() + ")");
            }
            for (WmBridge.ModInfo mod : bridge.mods()) {
                String line = "мод " + mod.index() + " " + (mod.modName().isBlank() ? mod.packageName() : mod.modName())
                        + " [" + mod.statusText() + "] meta v" + mod.metaFormat()
                        + " callAbi " + mod.callAbi()
                        + (mod.buildMs() > 0 ? " сборка " + mod.buildMs() + " мс" : "")
                        + (mod.reason().isBlank() ? "" : " причина: " + mod.reason());
                if (mod.status() == WmBridge.MOD_LOADED) {
                    WmLog.info(line);
                } else {
                    WmLog.warn(line);
                }
            }

            if (config.tickEventId() > 0) {
                int tickStatus = bridge.setTickEvent(config.tickEventId());
                if (tickStatus == WmBridge.OK) {
                    bus.bindTickEvent(config.tickEventId());
                    WmLog.info("событие тика привязано в ядре: " + config.tickEventId());
                } else {
                    WmLog.warn("wml_set_tick_event(" + config.tickEventId() + "): " + tickStatus
                            + " (" + bridge.lastErrorText() + ")");
                }
            }

            for (WmConfig.EventBinding binding : config.events()) {
                int bindStatus = bridge.bindEvent(binding.id(), binding.fqn());
                if (bindStatus == WmBridge.OK) {
                    WmLog.info("событие " + binding.id() + " привязано к " + binding.fqn());
                } else {
                    WmLog.warn("событие " + binding.id() + " не привязано: " + bindStatus
                            + " (" + bridge.lastErrorText() + ")");
                }
            }

            if (config.strict() && bridge.modCount() == 0) {
                fail("strict: в " + modsDir + " не загрузилось ни одного мода");
            }
            return bridge;
        } catch (IOException | UnsatisfiedLinkError | SecurityException e) {
            WmLog.error("нативное ядро не загружено (" + lib + "): " + e + " — продолжаем без него", e);
            if (config.strict()) {
                throw new IllegalStateException("WmLoader strict: ядро не загружено", e);
            }
            return null;
        }
    }

    static void checkJava(int required) {
        int actual = Runtime.version().feature();
        if (actual < required) {
            fail("нужна Java " + required + ", запущено " + Runtime.version()
                    + " (" + System.getProperty("java.home") + ")");
        }
    }

    static Path home() {
        String configured = System.getProperty("wmloader.home");
        if (configured != null && !configured.isBlank()) {
            return Path.of(configured).toAbsolutePath();
        }
        try {
            Path codeSource = Path.of(WmPremain.class.getProtectionDomain()
                    .getCodeSource()
                    .getLocation()
                    .toURI());
            Path parent = Files.isDirectory(codeSource) ? codeSource : codeSource.getParent();
            return parent.toAbsolutePath();
        } catch (Exception e) {
            return Path.of(".").toAbsolutePath();
        }
    }

    static void fail(String message) {
        WmLog.fatal(message);
        throw new IllegalStateException("WmLoader: " + message);
    }
}
