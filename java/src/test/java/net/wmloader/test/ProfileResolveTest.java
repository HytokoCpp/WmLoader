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

    /**
     * Fallback точек контента: если основная цель исчезнет из jar, резолвер обязан взять запасную
     * и поменять тип инъекции. Проверяем на реальном jar, подменив дескриптор основной цели.
     */
    private static void fallbackForContent(VersionProfile profile) throws Exception {
        var spec = profile.point("creative.tab-build");
        if (spec == null || spec.fallback() == null) {
            TestSupport.check(false, "у creative.tab-build должен быть fallback для контента");
            return;
        }
        var brokenCandidate = new net.wmloader.profile.Candidate(
                spec.candidates().get(0).className(),
                spec.candidates().get(0).name(),
                "(Lnet/minecraft/world/item/CreativeModeTab$ItemDisplayParameters;)V9",
                java.util.List.of());
        var brokenSpec = new net.wmloader.profile.PointSpec(
                spec.id(), spec.sides(), spec.kind(), java.util.List.of(brokenCandidate),
                spec.required(), spec.onMissing(), spec.capture(), spec.features(),
                spec.since(), spec.mode(), spec.redirect(), spec.fallback());
        try (var source = new net.wmloader.profile.JarClassSource(TestSupport.referenceJar())) {
            var report = PointResolver.resolve(
                    single(brokenSpec, profile), source, "client", PointIndex.supportedKinds());
            var status = report.status("creative.tab-build");
            TestSupport.checkEquals(net.wmloader.profile.ResolutionReport.Status.RESOLVED_FALLBACK,
                    status, "fallback креатива срабатывает, когда основная цель не найдена");
            var resolved = report.resolved().get("creative.tab-build");
            TestSupport.checkNotNull(resolved, "fallback-точка резолвится в класс");
            if (resolved != null) {
                TestSupport.checkEquals("advice-enter", resolved.actualKind().jsonName(),
                        "fallback меняет тип инъекции на advice-enter");
                TestSupport.checkEquals("getDisplayItems", resolved.methodName(),
                        "fallback целится в getDisplayItems");
            }
        }
    }

    /** Профиль из одной точки — чтобы не мешать остальным проверкам. */
    private static VersionProfile single(
            net.wmloader.profile.PointSpec spec, VersionProfile base) {
        String json = """
                {
                  "schema": 1,
                  "id": "test-single",
                  "game": { "name": "26.3", "worldVersion": 5023 },
                  "java": { "major": 25 },
                  "points": {}
                }
                """;
        String points = "{ \"" + spec.id() + "\": " + json_spec(spec) + " }";
        String text = json.replace("\"points\": {}", "\"points\": " + points);
        return net.wmloader.profile.ProfileLoader.parse(text, "test-single");
    }

    private static String json_spec(net.wmloader.profile.PointSpec spec) {
        StringBuilder sb = new StringBuilder("{");
        sb.append("\"sides\":[").append(String.join(",", spec.sides().stream().map(s -> "\"" + s + "\"").toList())).append("],");
        sb.append("\"inject\":\"").append(spec.kind().jsonName()).append("\",");
        sb.append("\"capture\":\"").append(spec.capture()).append("\",");
        sb.append("\"candidates\":[");
        for (int i = 0; i < spec.candidates().size(); i++) {
            var candidate = spec.candidates().get(i);
            if (i > 0) sb.append(',');
            sb.append("{\"class\":\"").append(candidate.className())
              .append("\",\"name\":\"").append(candidate.name())
              .append("\",\"desc\":\"").append(candidate.desc()).append("\"}");
        }
        sb.append("],");
        var fallback = spec.fallback();
        sb.append("\"fallback\":{\"inject\":\"").append(fallback.kind().jsonName()).append("\",\"candidates\":[");
        for (int i = 0; i < fallback.candidates().size(); i++) {
            var candidate = fallback.candidates().get(i);
            if (i > 0) sb.append(',');
            sb.append("{\"class\":\"").append(candidate.className())
              .append("\",\"name\":\"").append(candidate.name())
              .append("\",\"desc\":\"").append(candidate.desc()).append("\"}");
        }
        sb.append("]}");
        return sb.append("}").toString();
    }

    public static void main(String[] args) throws Exception {
        TestSupport.requireGame("ProfileResolveTest");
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
        fallbackForContent(profile);

        System.exit(TestSupport.finish("ProfileResolveTest"));
    }
}
