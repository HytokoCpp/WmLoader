package net.wmloader.profile;

import java.util.List;
import java.util.Set;

/**
 * Резолв точек профиля против реального jar или загрузчика.
 * Уровень поддержки типа инъекции передаётся снаружи: неподдержанные типы получают статус
 * {@code deferred}, а не {@code missing} — точка в jar есть, но применять её этот билд ещё не умеет.
 */
public final class PointResolver {

    private PointResolver() {
    }

    public static ResolutionReport resolve(
            VersionProfile profile, ClassSource source, String side, Set<InjectKind> supportedKinds) {
        ResolutionReport report = new ResolutionReport(side);
        int index = 0;

        for (PointSpec spec : profile.points().values()) {
            if (!spec.appliesTo(side)) {
                report.record(spec.id(), ResolutionReport.Status.SKIPPED_SIDE);
                continue;
            }

            Match match = find(source, spec.candidates());
            InjectKind kind = spec.kind();
            RedirectSpec redirect = spec.redirect();
            ResolutionReport.Status status;

            if (match == null && spec.fallback() != null) {
                Match fallbackMatch = find(source, spec.fallback().candidates());
                if (fallbackMatch != null) {
                    match = fallbackMatch;
                    kind = spec.fallback().kind();
                    redirect = spec.fallback().redirect();
                    status = supportedKinds.contains(kind)
                            ? ResolutionReport.Status.RESOLVED_FALLBACK
                            : ResolutionReport.Status.DEFERRED;
                    report.note(spec.id() + ": основная цель не найдена, использован fallback ("
                            + kind.jsonName() + ")");
                } else {
                    status = ResolutionReport.Status.MISSING;
                }
            } else if (match == null) {
                status = ResolutionReport.Status.MISSING;
            } else {
                status = supportedKinds.contains(kind)
                        ? ResolutionReport.Status.RESOLVED
                        : ResolutionReport.Status.DEFERRED;
            }

            if (match == null) {
                report.record(spec.id(), ResolutionReport.Status.MISSING);
                report.note(spec.id() + ": не найдено ни одного кандидата ("
                        + spec.candidates().get(0).describe() + (spec.candidates().size() > 1 ? " и др." : "")
                        + ")" + (spec.required() ? " — точка обязательная" : ""));
                continue;
            }

            report.record(spec.id(), status);
            if (status == ResolutionReport.Status.DEFERRED) {
                report.note(spec.id() + ": точка найдена, тип " + kind.jsonName()
                        + " в этой сборке ещё не реализован — отложено");
                continue;
            }

            if (kind == InjectKind.REDIRECT_CALL && redirect == null) {
                report.record(spec.id(), ResolutionReport.Status.MISSING);
                report.note(spec.id() + ": тип redirect-call без описания redirect — точка не применима");
                continue;
            }

            ResolvedPoint point =
                    new ResolvedPoint(spec.id(), spec, match.candidate, match.desc, kind, redirect, index++);
            report.recordResolved(point);
        }

        return report;
    }

    private record Match(Candidate candidate, String desc) {
    }

    private static Match find(ClassSource source, List<Candidate> candidates) {
        for (Candidate candidate : candidates) {
            if (!source.hasClass(candidate.className())) {
                continue;
            }
            List<String[]> methods = source.methods(candidate.className());
            for (String desc : candidate.descriptors()) {
                for (String[] method : methods) {
                    if (method[0].equals(candidate.name()) && method[1].equals(desc)) {
                        return new Match(candidate, desc);
                    }
                }
            }
        }
        return null;
    }
}
