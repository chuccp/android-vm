package android.view;

/** Search request metadata for {@link Window.Callback#onSearchRequested(SearchEvent)}. */
public class SearchEvent {
    private final InputDevice inputDevice;

    public SearchEvent(InputDevice inputDevice) {
        this.inputDevice = inputDevice;
    }

    public InputDevice getInputDevice() {
        return inputDevice;
    }
}
