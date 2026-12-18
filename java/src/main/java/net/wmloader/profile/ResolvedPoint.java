// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.profile;

/** Привязка точки профиля к конкретному классу, методу и дескриптору, найденным в jar. */
public record ResolvedPoint(
        String pointId,
        PointSpec spec,
        Candidate candidate,
        String actualDesc,
        InjectKind actualKind,
        RedirectSpec redirect,
        int index) {

    public String className() {
        return candidate.className();
    }

    public String methodName() {
        return candidate.name();
    }

    public String describe() {
        return pointId + " -> " + candidate.className() + "#" + candidate.name() + actualDesc;
    }
}
