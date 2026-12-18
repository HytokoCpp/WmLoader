// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.profile;

import java.util.Collections;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/** Разобранный профиль версии Minecraft (§5.1 отчёта WMLO-4). */
public final class VersionProfile {

    private final int schema;
    private final String id;
    private final String gameName;
    private final int worldVersion;
    private final int protocol;
    private final int javaMajor;
    private final List<String> vmArgs;
    private final Map<String, String> entrypoints;
    private final String mappingsType;
    private final Map<String, PointSpec> points;

    VersionProfile(
            int schema,
            String id,
            String gameName,
            int worldVersion,
            int protocol,
            int javaMajor,
            List<String> vmArgs,
            Map<String, String> entrypoints,
            String mappingsType,
            Map<String, PointSpec> points) {
        this.schema = schema;
        this.id = id;
        this.gameName = gameName;
        this.worldVersion = worldVersion;
        this.protocol = protocol;
        this.javaMajor = javaMajor;
        this.vmArgs = List.copyOf(vmArgs);
        this.entrypoints = Collections.unmodifiableMap(new LinkedHashMap<>(entrypoints));
        this.mappingsType = mappingsType;
        this.points = Collections.unmodifiableMap(new LinkedHashMap<>(points));
    }

    public int schema() {
        return schema;
    }

    public String id() {
        return id;
    }

    public String gameName() {
        return gameName;
    }

    public int worldVersion() {
        return worldVersion;
    }

    public int protocol() {
        return protocol;
    }

    public int javaMajor() {
        return javaMajor;
    }

    public List<String> vmArgs() {
        return vmArgs;
    }

    public String entrypoint(String side) {
        return entrypoints.get(side);
    }

    public String mappingsType() {
        return mappingsType;
    }

    public Map<String, PointSpec> points() {
        return points;
    }

    public PointSpec point(String pointId) {
        return points.get(pointId);
    }
}
