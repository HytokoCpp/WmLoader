// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.nio.file.Path;
import java.util.Map;
import net.wmloader.profile.JarClassSource;
import net.wmloader.profile.PointResolver;
import net.wmloader.profile.PointSpec;
import net.wmloader.profile.ProfileLoader;
import net.wmloader.profile.ResolutionReport;
import net.wmloader.profile.VersionProfile;
import net.wmloader.transform.PointIndex;

/**
 * Профиль 26.3 против настоящего jar игры: каждая точка должна найтись по (класс, имя, дескриптор),
 * а незакрытые обязательные точки — отсутствовать.
 */
public final class ProfileResolveTest {

    public static void main(String[] args) throws Exception {
        Path jar = TestSupport.referenceJar();
        Path profileFile = TestSupport.profileFile();
        System.out.println("jar: " + jar);
        System.out.println("профиль: " + profileFile);

        VersionProfile profile = ProfileLoader.load(profileFile);
        TestSupport.checkEquals("minecraft-26.3", profile.id(), "id профиля");
        int expectedPoints = profile.points().size();
        TestSupport.check(expectedPoints >= 43, "в профиле не меньше 43 точек, получено " + expectedPoints);
        TestSupport.checkEquals(25, profile.javaMajor(), "требуемая Java");

        java.util.Set<String> applicableIds = new java.util.HashSet<>();
        int resolvedTotal = 0;

        try (JarClassSource source = new JarClassSource(jar)) {
            for (String side : new String[] {"client", "server"}) {
                ResolutionReport report = PointResolver.resolve(profile, source, side, PointIndex.supportedKinds());

                for (Map.Entry<String, ResolutionReport.Status> entry : report.statuses().entrySet()) {
                    PointSpec spec = profile.point(entry.getKey());
                    var status = entry.getValue();

                    if (!spec.appliesTo(side)) {
                        TestSupport.checkEquals(ResolutionReport.Status.SKIPPED_SIDE, status,
                                "точка " + spec.id() + " не относится к стороне " + side);
                        continue;
                    }
                    applicableIds.add(spec.id());
                    TestSupport.check(status != ResolutionReport.Status.SKIPPED_SIDE,
                            "точка " + spec.id() + " обязана рассматриваться на стороне " + side);

                    if (PointIndex.supportedKinds().contains(spec.kind())) {
                        boolean ok = status == ResolutionReport.Status.RESOLVED
                                || status == ResolutionReport.Status.RESOLVED_FALLBACK;
                        TestSupport.check(ok, "точка " + spec.id() + " (" + side + "), тип " + spec.kind().jsonName()
                                + ", должна резолвиться в jar, статус " + status);
                        if (ok) {
                            resolvedTotal++;
                        }
                    } else {
                        TestSupport.check(status == ResolutionReport.Status.DEFERRED,
                                "точка " + spec.id() + " типа " + spec.kind().jsonName()
                                        + " в этой сборке должна быть отложена, статус " + status);
                    }
                    TestSupport.check(status != ResolutionReport.Status.MISSING,
                            "точка " + spec.id() + " (" + side + ") не должна быть MISSING");
                }

                TestSupport.check(report.missingRequired().isEmpty(),
                        "нет незакрытых обязательных точек на стороне " + side
                                + ", получено: " + report.missingRequired());
                TestSupport.check(!report.resolved().isEmpty(), "на стороне " + side + " есть что инъецировать");
            }
        }

        TestSupport.checkEquals(expectedPoints, applicableIds.size(), "суммарно точки покрывают обе стороны без потерь");
        TestSupport.check(resolvedTotal > 30, "готово к инъекции точек: " + resolvedTotal);
        System.exit(TestSupport.finish("ProfileResolveTest"));
    }
}
