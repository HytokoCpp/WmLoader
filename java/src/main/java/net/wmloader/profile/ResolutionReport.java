// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.profile;

import java.util.ArrayList;
import java.util.Collections;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/** Итог резолва профиля: что нашли, что потеряли и что пока не умеем применять. */
public final class ResolutionReport {

    public enum Status {
        RESOLVED("resolved"),
        RESOLVED_FALLBACK("resolved(fallback)"),
        DEFERRED("deferred(kind)"),
        MISSING("missing"),
        SKIPPED_SIDE("skipped(side)");

        private final String label;

        Status(String label) {
            this.label = label;
        }

        public String label() {
            return label;
        }
    }

    private final String side;
    private final Map<String, Status> statuses = new LinkedHashMap<>();
    private final Map<String, ResolvedPoint> resolved = new LinkedHashMap<>();
    private final List<String> diagnostics = new ArrayList<>();

    public ResolutionReport(String side) {
        this.side = side;
    }

    public String side() {
        return side;
    }

    void record(String pointId, Status status) {
        statuses.put(pointId, status);
    }

    void recordResolved(ResolvedPoint point) {
        resolved.put(point.pointId(), point);
    }

    void note(String message) {
        diagnostics.add(message);
    }

    public Status status(String pointId) {
        return statuses.get(pointId);
    }

    public Map<String, Status> statuses() {
        return Collections.unmodifiableMap(statuses);
    }

    /** Точки, готовые к инъекции (включая разрешённые через fallback). */
    public Map<String, ResolvedPoint> resolved() {
        return Collections.unmodifiableMap(resolved);
    }

    public List<String> diagnostics() {
        return Collections.unmodifiableList(diagnostics);
    }

    public int count(Status status) {
        int n = 0;
        for (Status value : statuses.values()) {
            if (value == status) {
                n++;
            }
        }
        return n;
    }

    /** Точки, отсутствие которых обязано остановить загрузку. */
    public List<String> missingRequired() {
        List<String> result = new ArrayList<>();
        for (Map.Entry<String, Status> entry : statuses.entrySet()) {
            if (entry.getValue() == Status.MISSING && !resolved.containsKey(entry.getKey())) {
                result.add(entry.getKey());
            }
        }
        return result;
    }

    public String render() {
        StringBuilder sb = new StringBuilder();
        sb.append("резолв профиля (сторона ").append(side).append("): ");
        sb.append(count(Status.RESOLVED)).append(" resolved, ");
        sb.append(count(Status.RESOLVED_FALLBACK)).append(" fallback, ");
        sb.append(count(Status.DEFERRED)).append(" deferred, ");
        sb.append(count(Status.MISSING)).append(" missing, ");
        sb.append(count(Status.SKIPPED_SIDE)).append(" skipped\n");
        for (Map.Entry<String, Status> entry : statuses.entrySet()) {
            if (entry.getValue() == Status.SKIPPED_SIDE) {
                continue;
            }
            ResolvedPoint point = resolved.get(entry.getKey());
            sb.append("  ").append(String.format("%-18s", entry.getValue().label())).append(entry.getKey());
            if (point != null) {
                sb.append(" -> ").append(point.candidate().className()).append('#')
                        .append(point.candidate().name()).append(point.actualDesc());
            }
            sb.append('\n');
        }
        for (String note : diagnostics) {
            sb.append("  ! ").append(note).append('\n');
        }
        return sb.toString();
    }
}
