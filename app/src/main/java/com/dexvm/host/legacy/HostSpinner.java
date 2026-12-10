package com.dexvm.host.legacy;

import android.content.Context;
import android.view.View;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.Spinner;

import java.util.ArrayList;
import java.util.List;

/** Spinner backed by the guest adapter's item labels and selection position. */
final class HostSpinner extends Spinner {
    interface OnGuestSelection {
        void onSelected(int position);
    }

    private final List<String> labels = new ArrayList<>();
    private final ArrayAdapter<String> adapter;
    private OnGuestSelection guestSelection;
    private boolean applyingSelection;
    private int lastAppliedSelection = -1;

    HostSpinner(Context context) {
        super(context);
        adapter = new ArrayAdapter<>(context, android.R.layout.simple_spinner_item, labels);
        adapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        setAdapter(adapter);
        setOnItemSelectedListener(new OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> parent, View view, int position, long id) {
                if (!applyingSelection && guestSelection != null
                        && position != lastAppliedSelection) {
                    lastAppliedSelection = position;
                    guestSelection.onSelected(position);
                }
            }

            @Override
            public void onNothingSelected(AdapterView<?> parent) {
            }
        });
    }

    void applyItems(String joinedItems, int selectedPosition) {
        labels.clear();
        if (joinedItems != null && !joinedItems.isEmpty()) {
            String[] items = joinedItems.split("\n", -1);
            for (String item : items) labels.add(item);
        }
        applyingSelection = true;
        try {
            adapter.notifyDataSetChanged();
            if (!labels.isEmpty()) {
                int bounded = Math.max(0, Math.min(selectedPosition, labels.size() - 1));
                lastAppliedSelection = bounded;
                setSelection(bounded);
            }
        } finally {
            applyingSelection = false;
        }
    }

    void setGuestSelectionListener(OnGuestSelection listener) {
        guestSelection = listener;
    }
}
