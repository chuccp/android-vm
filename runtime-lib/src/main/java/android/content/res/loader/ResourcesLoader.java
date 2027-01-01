package android.content.res.loader;

import java.util.ArrayList;
import java.util.List;

/** 资源加载器（AOSP android.content.res.loader.ResourcesLoader 兼容面）。 */
public class ResourcesLoader {
    private final List<ResourcesProvider> mProviders = new ArrayList<>();

    public ResourcesLoader() {
    }

    public ResourcesLoader(ResourcesLoader other) {
        if (other != null) {
            synchronized (other) {
                mProviders.addAll(other.mProviders);
            }
        }
    }

    public void addProvider(ResourcesProvider resourcesProvider) {
        if (resourcesProvider != null) mProviders.add(resourcesProvider);
    }

    public void setProviders(List<ResourcesProvider> providers) {
        mProviders.clear();
        if (providers != null) mProviders.addAll(providers);
    }

    public List<ResourcesProvider> getProviders() {
        return new ArrayList<>(mProviders);
    }

    public void clearProviders() {
        mProviders.clear();
    }
}
