package android.os;

/** Android user identity value. */
public final class UserHandle {
    private final int mHandle;

    public UserHandle(int handle) {
        mHandle = handle;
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
