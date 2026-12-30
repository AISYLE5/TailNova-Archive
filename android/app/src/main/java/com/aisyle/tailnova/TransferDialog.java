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
	private final TextView title, sub, detail, bytes, cancel, minimize, recipientCancel;
	private final SendService.Job job;
	private final ProgressBar bar;

	TransferDialog(Activity a, SendService.Job job, Runnable background) {
		this.a = a; this.job = job;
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
		minimize = button(R.string.send_background);
		minimize.setOnClickListener(v -> background.run());
		LinearLayout.LayoutParams secondary = new LinearLayout.LayoutParams(0, -1, 1);
		secondary.setMarginStart(dp(8));
		buttons.addView(minimize, secondary);
		column.addView(buttons, buttonParams());
		recipientCancel = button(R.string.send_cancel_recipient);
		recipientCancel.setOnClickListener(v -> {
			java.util.List<SendService.Recipient> recipients = job.cancellableRecipients();
			if (recipients.isEmpty()) return;
			String[] labels = new String[recipients.size()];
			for (int i = 0; i < labels.length; i++) {
				SendService.Recipient target = recipients.get(i);
				labels[i] = target.label + " · " + target.token.substring(target.token.lastIndexOf('|') + 1);
			}
			Sheet.choice(a, a.getString(R.string.send_cancel_recipient), labels, -1,
					i -> job.cancelRecipient(recipients.get(i)));
		});
		column.addView(recipientCancel, buttonParams());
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
		bar.setIndeterminate(!state.finished && state.total < 0);
		if (state.finished) bar.setProgress(state.success ? 100 : 0);
		else if (state.total >= 0) bar.setProgress(state.percent());
		sub.setSingleLine(!state.finished);
		if (state.finished) sub.setMaxLines(3);
		bytes.setVisibility(state.recipients ? View.GONE : View.VISIBLE);
		MainActivity.setText(bytes, state.byteLine(a));
		cancel.setEnabled(!state.finished && state.heading != R.string.send_cancelling);
		minimize.setText(state.finished ? R.string.done : R.string.send_background);
		cancel.setAlpha(cancel.isEnabled() ? 1f : 0.55f);
		recipientCancel.setVisibility(!state.finished && job.recipients > 1 && !job.cancellableRecipients().isEmpty() ? View.VISIBLE : View.GONE);
	}

	void dismiss() {
		sheet.dismiss();
	}
}
