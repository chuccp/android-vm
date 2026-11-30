package com.coke.target;

import android.graphics.Color;
import android.os.Bundle;
import android.view.Gravity;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.fragment.app.Fragment;
import androidx.fragment.app.FragmentActivity;
import androidx.viewpager2.adapter.FragmentStateAdapter;

/** FragmentStateAdapter-backed pages used by the Component Lab pager. */
final class ComponentPagerAdapter extends FragmentStateAdapter {
    interface Pages {
        String title(int position);

        String body(int position);
    }

    private static final int PAGE_COUNT = 3;
    private final Pages pages;

    ComponentPagerAdapter(FragmentActivity activity, Pages pages) {
        super(activity);
        this.pages = pages;
    }

    @NonNull
    @Override
    public Fragment createFragment(int position) {
        ComponentPageFragment fragment = new ComponentPageFragment();
        Bundle args = new Bundle();
        args.putString("title", pages.title(position));
        args.putString("body", pages.body(position));
        fragment.setArguments(args);
        return fragment;
    }

    @Override
    public int getItemCount() {
        return PAGE_COUNT;
    }

    public static final class ComponentPageFragment extends Fragment {
        @Override
        public View onCreateView(@NonNull LayoutInflater inflater, ViewGroup container,
                                 Bundle savedInstanceState) {
            LinearLayout page = new LinearLayout(requireContext());
            page.setOrientation(LinearLayout.VERTICAL);
            page.setGravity(Gravity.CENTER);
            page.setPadding(24, 24, 24, 24);
            page.setBackgroundColor(Color.rgb(244, 248, 245));
            Bundle args = getArguments();
            TextView title = new TextView(requireContext());
            title.setText(args != null ? args.getString("title") : "Fragment page");
            title.setTextColor(Color.rgb(14, 55, 49));
            title.setTextSize(18);
            title.setGravity(Gravity.CENTER);
            TextView body = new TextView(requireContext());
            body.setText(args != null ? args.getString("body") : "FragmentStateAdapter");
            body.setTextColor(Color.rgb(105, 117, 135));
            body.setTextSize(13);
            body.setGravity(Gravity.CENTER);
            page.addView(title);
            page.addView(body);
            return page;
        }
    }
}
