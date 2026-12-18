// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.bootstrap;

import java.io.IOException;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.net.URL;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Set;
import net.wmloader.profile.JarClassSource;
import net.wmloader.profile.PointResolver;
import net.wmloader.profile.ProfileLoader;
import net.wmloader.profile.ResolutionReport;
import net.wmloader.profile.VersionProfile;
import net.wmloader.runtime.WmLog;
import net.wmloader.runtime.WmRuntime;
import net.wmloader.transform.PointIndex;
import net.wmloader.transform.WmTransformer;

/**
 * Режим B: точка входа вместо mainClass игры. Поднимает {@link TransformClassLoader} над
 * client.jar и вызывает штатный {@code Main.main} рефлексией. В обычном запуске не используется.
 */
public final class WmBootstrap {

    private WmBootstrap() {
    }

    public static void main(String[] args) throws Throwable {
        Path home = WmPremain.home();
        WmLog.bindFile(home.resolve("logs").resolve("wmloader.log"));
        WmLog.info("WmLoader classloader: home=" + home);

        WmConfig config = WmConfig.load(home);
        Path jar = Path.of(System.getProperty("wmloader.clientJar", ""));
        if (!Files.isRegularFile(jar)) {
            WmPremain.fail("режим classloader требует -Dwmloader.clientJar=<путь к client.jar>, получено: '" + jar + "'");
        }

        VersionProfile profile = ProfileLoader.load(config.profileFile(home));
        WmPremain.checkJava(profile.javaMajor());

        try (JarClassSource source = new JarClassSource(jar)) {
            ResolutionReport report = PointResolver.resolve(profile, source, config.side(), PointIndex.supportedKinds());
            WmLog.block(report.render());
            if (report.resolved().isEmpty()) {
                WmPremain.fail("профиль " + profile.id() + " не дал применимых точек");
            }
            PointIndex index = PointIndex.of(report.resolved().values());
            WmTransformer transformer = new WmTransformer(index, config.verify());
            Set<String> owned = TransformClassLoader.ownedPackages(jar);

            String mainClass = profile.entrypoint("client");
            try (TransformClassLoader loader = new TransformClassLoader(
                    new URL[] {jar.toUri().toURL()}, ClassLoader.getSystemClassLoader(), owned, transformer)) {
                Thread.currentThread().setContextClassLoader(loader);
                WmRuntime.install(new WmRuntime(profile, report, transformer, home, config.contentProviders()));
                Method main = loader.loadClass(mainClass).getMethod("main", String[].class);
                try {
                    main.invoke(null, (Object) args);
                } catch (InvocationTargetException e) {
                    throw e.getCause();
                }
            }
        } catch (IOException e) {
            WmPremain.fail("не читается client.jar " + jar + ": " + e.getMessage());
        }
    }
}
