package wmfixture;

/** Класс-мишень для проверки инъекции без зависимости от Minecraft. */
public final class Fixture {

    public Fixture() {
    }

    public static int ping(int value) {
        return value + 1;
    }

    public int bump(int value) {
        return value * 2;
    }
}
