// SPDX-License-Identifier: BSD-3-Clause
package com.aisyle.tailnova;

import android.app.Activity;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

/** Keep the transfer context and progress track in place through confirmation. */
final class TransferDialog {
	private final Activity a;
	private final Sheet sheet;
	private final TextView title, sub, detail, bytes, cancel;
	private final ProgressBar bar;

	TransferDialog(Activity a, SendService.Job job, Runnable background) {
		this.a = a;
		sheet = Sheet.card(a);
		LinearLayout column = new LinearLayout(a);
		column.setOrientation(LinearLayout.VERTICAL);
		title = heading(R.string.send_progress_title, R.drawable.ic_send);
		column.setGravity(Gravity.CENTER_HORIZONTAL);
		column.addView(title, new LinearLayout.LayoutParams(-2, -2));
		sub = line(14, Theme.text2);
		sub.setSingleLine(true);
		sub.setEllipsize(TextUtils.TruncateAt.MIDDLE);
		column.addView(sub);

		bar = new ProgressBar(a, null, android.R.attr.progressBarStyleHorizontal);
		bar.setMax(100);
		bar.setIndeterminateTintList(ColorStateList.valueOf(Theme.accent));
		bar.setProgressTintList(ColorStateList.valueOf(Theme.accent));
		LinearLayout.LayoutParams track = new LinearLayout.LayoutParams(-1, dp(12));
		track.topMargin = dp(14);
		column.addView(bar, track);

		bytes = line(12, Theme.text2);
		detail = line(12, Theme.hint);
		column.addView(bytes);
		column.addView(detail);
		LinearLayout buttons = new LinearLayout(a);
		cancel = button(R.string.send_cancel);
		cancel.setOnClickListener(v -> job.requestCancel());
		buttons.addView(cancel, new LinearLayout.LayoutParams(0, -1, 1));
		TextView minimize = button(R.string.send_background);
		minimize.setOnClickListener(v -> background.run());
		LinearLayout.LayoutParams secondary = new LinearLayout.LayoutParams(0, -1, 1);
		secondary.setMarginStart(dp(8));
		buttons.addView(minimize, secondary);
		column.addView(buttons, buttonParams());
		sheet.add(column);
		sheet.locked().show();
	}

	private int dp(int size) { return Sheet.dp(a, size); }

	private LinearLayout.LayoutParams buttonParams() {
		LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
		params.topMargin = dp(18);
		return params;
	}

	private TextView button(int label) {
		TextView view = Ui.tonal(a, a.getString(label));
		view.setMinimumHeight(dp(48));
		view.setPadding(dp(8), dp(10), dp(8), dp(10));
		return view;
	}

	private TextView heading(int label, int icon) {
		TextView view = line(17, Theme.text);
		view.setTypeface(null, Typeface.BOLD);
		view.setText(label);
		Drawable symbol = a.getDrawable(icon).mutate();
		symbol.setTint(Theme.accent);
		symbol.setBounds(0, 0, dp(21), dp(21));
		view.setCompoundDrawablesRelative(symbol, null, null, null);
		view.setCompoundDrawablePadding(dp(8));
		return view;
	}

	private TextView line(float size, int color) {
		TextView view = Ui.label(a, "", size, color);
		view.setGravity(Gravity.CENTER);
		view.setPadding(0, dp(7), 0, 0);
		view.setLineSpacing(dp(3), 1f);
		return view;
	}

	void render(SendService.State state) {
		MainActivity.setText(title, a.getString(state.heading));
		MainActivity.setText(sub, state.label);
		MainActivity.setText(detail, state.detail == null ? "" : state.detail);
		bar.setIndeterminate(state.total < 0);
		if (state.total >= 0) bar.setProgress(state.percent());
		bytes.setVisibility(state.recipients ? View.GONE : View.VISIBLE);
		MainActivity.setText(bytes, state.byteLine(a));
		cancel.setEnabled(state.heading != R.string.send_cancelling);
		cancel.setAlpha(cancel.isEnabled() ? 1f : 0.55f);
	}

	void dismiss() {
		sheet.dismiss();
	}
}
