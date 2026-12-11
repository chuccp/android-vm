package java.lang;

/**
 * Guest stack frame projection required by Thread and Throwable.
 *
 * <p>The VM creates instances from live Guest frames; this class owns only the
 * public snapshot shape and its value semantics.
 */
public final class StackTraceElement {
    private String declaringClass;
    private String methodName;
    private String fileName;
    private int lineNumber;
    private String moduleName;
    private String moduleVersion;
    private String classLoaderName;

    public StackTraceElement(String declaringClass, String methodName,
                             String fileName, int lineNumber) {
        if (declaringClass == null || methodName == null) {
            throw new NullPointerException("declaringClass/methodName");
        }
        this.declaringClass = declaringClass;
        this.methodName = methodName;
        this.fileName = fileName;
        this.lineNumber = lineNumber;
    }

    public String getClassName() {
        return declaringClass;
    }

    public String getMethodName() {
        return methodName;
    }

    public String getFileName() {
        return fileName;
    }

    public int getLineNumber() {
        return lineNumber;
    }

    public String getModuleName() {
        return moduleName;
    }

    public String getModuleVersion() {
        return moduleVersion;
    }

    public String getClassLoaderName() {
        return classLoaderName;
    }

    public boolean isNativeMethod() {
        return lineNumber == -2;
    }

    @Override
    public String toString() {
        StringBuilder out = new StringBuilder();
        if (classLoaderName != null && classLoaderName.length() > 0) {
            out.append(classLoaderName).append('/');
        }
        if (moduleName != null && moduleName.length() > 0) {
            out.append(moduleName);
            if (moduleVersion != null && moduleVersion.length() > 0) {
                out.append('@').append(moduleVersion);
            }
            out.append('/');
        }
        out.append(declaringClass).append('.').append(methodName);
        if (fileName != null) {
            out.append('(').append(fileName);
            if (lineNumber >= 0) out.append(':').append(lineNumber);
            out.append(')');
        } else {
            out.append(isNativeMethod() ? "(Native Method)" : "(Unknown Source)");
        }
        return out.toString();
    }

    @Override
    public boolean equals(Object object) {
        if (object == this) return true;
        if (!(object instanceof StackTraceElement)) return false;
        StackTraceElement other = (StackTraceElement) object;
        return lineNumber == other.lineNumber
                && equal(declaringClass, other.declaringClass)
                && equal(methodName, other.methodName)
                && equal(fileName, other.fileName)
                && equal(moduleName, other.moduleName)
                && equal(moduleVersion, other.moduleVersion)
                && equal(classLoaderName, other.classLoaderName);
    }

    @Override
    public int hashCode() {
        int result = hash(declaringClass);
        result = 31 * result + hash(methodName);
        result = 31 * result + hash(fileName);
        result = 31 * result + lineNumber;
        result = 31 * result + hash(moduleName);
        result = 31 * result + hash(moduleVersion);
        result = 31 * result + hash(classLoaderName);
        return result;
    }

    private static boolean equal(String left, String right) {
        return left == null ? right == null : left.equals(right);
    }

    private static int hash(String value) {
        return value == null ? 0 : value.hashCode();
    }
}
