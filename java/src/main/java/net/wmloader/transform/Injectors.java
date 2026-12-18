package net.wmloader.transform;

import net.wmloader.profile.InjectKind;
import net.wmloader.profile.RedirectSpec;
import net.wmloader.profile.ResolvedPoint;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.Type;
import org.objectweb.asm.commons.AdviceAdapter;
import org.objectweb.asm.commons.Method;

/**
 * Реализация типов инъекции. Все они держат стек сбалансированным и не ломают кадры:
 * при {@code EXPAND_FRAMES} {@link AdviceAdapter} сам переписывает StackMapTable, когда
 * появляется новая локальная переменная (нужна только для wrap-return).
 */
public final class Injectors {

    private static final String HOOKS = "net/wmloader/runtime/Hooks";
    private static final Method ENTER_HOOK = Method.getMethod("void enter (int)");
    private static final Method EXIT_HOOK = Method.getMethod("void exit (int)");
    private static final Method WRAP_HOOK = Method.getMethod("java.lang.Object wrap (int, java.lang.Object)");

    private Injectors() {
    }

    static MethodVisitor apply(MethodVisitor delegate, int access, ResolvedPoint point) {
        String name = point.methodName();
        String desc = point.actualDesc();
        int index = point.index();
        return switch (point.actualKind()) {
            case ADVICE_ENTER -> new AdviceAdapter(Opcodes.ASM9, delegate, access, name, desc) {
                @Override
                protected void onMethodEnter() {
                    push(index);
                    invokeStatic(Type.getObjectType(HOOKS), ENTER_HOOK);
                }
            };
            case ADVICE_EXIT -> new AdviceAdapter(Opcodes.ASM9, delegate, access, name, desc) {
                @Override
                protected void onMethodExit(int opcode) {
                    push(index);
                    invokeStatic(Type.getObjectType(HOOKS), EXIT_HOOK);
                }
            };
            case WRAP_RETURN -> new AdviceAdapter(Opcodes.ASM9, delegate, access, name, desc) {
                @Override
                protected void onMethodExit(int opcode) {
                    if (opcode == Opcodes.RETURN || opcode == Opcodes.ATHROW) {
                        push(index);
                        invokeStatic(Type.getObjectType(HOOKS), EXIT_HOOK);
                        return;
                    }
                    Type returnType = Type.getReturnType(desc);
                    if (returnType.getSize() != 1) {
                        // long/double нельзя переставить через swap, а новая локальная ломает
                        // слияние кадров в методах с ветвлениями (проверено JVM: VerifyError).
                        throw new IllegalStateException("wrap-return не поддерживает возврат "
                                + returnType.getClassName() + " в " + name + desc);
                    }
                    // [value] -> [index, value] -> [index, Object] -> [Object] -> [value']
                    push(index);
                    swap();
                    box(returnType);
                    invokeStatic(Type.getObjectType(HOOKS), WRAP_HOOK);
                    unbox(returnType);
                }
            };
            case REDIRECT_CALL -> redirect(delegate, point.redirect());
            default -> throw new UnsupportedOperationException(
                    "тип инъекции " + point.actualKind().jsonName() + " не реализован в этой сборке");
        };
    }

    /** Подмена вызова: совпавший {@code owner.name desc} заменяется на явно заданный статический хендлер. */
    private static MethodVisitor redirect(MethodVisitor delegate, RedirectSpec spec) {
        String owner = spec.owner().replace('.', '/');
        String handlerOwner = spec.handlerOwner().replace('.', '/');
        return new MethodVisitor(Opcodes.ASM9, delegate) {
            @Override
            public void visitMethodInsn(int opcode, String currentOwner, String name, String descriptor, boolean isInterface) {
                if (currentOwner.equals(owner) && name.equals(spec.name()) && descriptor.equals(spec.desc())) {
                    super.visitMethodInsn(
                            Opcodes.INVOKESTATIC, handlerOwner, spec.handlerName(), spec.handlerDesc(), false);
                } else {
                    super.visitMethodInsn(opcode, currentOwner, name, descriptor, isInterface);
                }
            }
        };
    }

    static boolean needsMethodBody(InjectKind kind) {
        return kind != null;
    }
}
