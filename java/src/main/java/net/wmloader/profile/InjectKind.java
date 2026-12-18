// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.profile;

/** Тип инъекции точки. Имена совпадают со значениями поля {@code inject} в профиле версии. */
public enum InjectKind {
    ADVICE_ENTER("advice-enter"),
    ADVICE_EXIT("advice-exit"),
    REDIRECT_CALL("redirect-call"),
    WRAP_RETURN("wrap-return"),
    FIELD_GET("field-get"),
    FIELD_PUT("field-put");

    private final String jsonName;

    InjectKind(String jsonName) {
        this.jsonName = jsonName;
    }

    public String jsonName() {
        return jsonName;
    }

    public static InjectKind parse(String value, String where) {
        for (InjectKind kind : values()) {
            if (kind.jsonName.equals(value)) {
                return kind;
            }
        }
        throw new IllegalArgumentException(
                where + ": неизвестный тип инъекции '" + value + "', допустимы: advice-enter, advice-exit,"
                        + " redirect-call, wrap-return, field-get, field-put");
    }
}
