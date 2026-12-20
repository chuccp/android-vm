package android.os;

/** Android user identity value. */
public final class UserHandle {
    private final int mHandle;

    public UserHandle(int handle) {
        mHandle = handle;
    }

    private static final UserHandle SYSTEM_USER = new UserHandle(0);

    public static UserHandle getSystemUserHandle() {
        return SYSTEM_USER;
    }

    public static int myUserId() {
        return 0;
    }

    public static UserHandle getUserHandleForUid(int uid) {
        return new UserHandle(uid / 100000);
    }

    public int getIdentifier() {
        return mHandle;
    }

    @Override
    public int hashCode() {
        return mHandle;
    }

    @Override
    public boolean equals(Object other) {
        return other instanceof UserHandle && ((UserHandle) other).mHandle == mHandle;
    }

    @Override
    public String toString() {
        return "UserHandle{" + mHandle + "}";
    }
}
