package java.lang;

/** Placeholder for the optional Unicode name table; character properties live in CharacterData. */
final class CharacterName {
    private static final CharacterName INSTANCE = new CharacterName();

    static CharacterName getInstance() {
        return INSTANCE;
    }

    String getName(int codePoint) {
        return null;
    }

    int getCodePoint(String name) {
        return -1;
    }
}
