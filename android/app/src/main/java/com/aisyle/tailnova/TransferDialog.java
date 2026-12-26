// SPDX-License-Identifier: BSD-3-Clause
package com.aisyle.tailnova;

import android.app.Activity;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

/** Keep the transfer context and progress track in place through confirmation. */
final class TransferDialog {
	private final Activity a;
	private final Sheet sheet;
	private final LinearLayout column, progress, result;
	private final TextView title, sent, sub, detail, bytes, cancel, summary, done;
	private final ProgressBar bar;
	private final Runnable close;
	private boolean finished;

	TransferDialog(Activity a, SendService.Job job, Runnable background) {
		this.a = a;
		sheet = Sheet.card(a);
		close = sheet::dismiss;
		column = stack();
		FrameLayout heading = new FrameLayout(a);
		title = heading(R.string.send_progress_title, R.drawable.ic_send);
		sent = heading(R.string.send_done, R.drawable.ic_check);
		sent.setVisibility(View.INVISIBLE);
		heading.addView(title);
		heading.addView(sent);
		column.addView(heading);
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

		// INVISIBLE keeps the measured height, including wrapped localized labels.
		FrameLayout footer = new FrameLayout(a);
		progress = stack();
		bytes = line(12, Theme.text2);
		detail = line(12, Theme.hint);
		progress.addView(bytes);
		progress.addView(detail);
		LinearLayout buttons = new LinearLayout(a);
		cancel = button(R.string.send_cancel);
		cancel.setOnClickListener(v -> {
			if (!finished) job.requestCancel();
		});
		buttons.addView(cancel, new LinearLayout.LayoutParams(0, -1, 1));
		TextView minimize = button(R.string.send_background);
		minimize.setOnClickListener(v -> {
			if (!finished) background.run();
		});
		LinearLayout.LayoutParams secondary = new LinearLayout.LayoutParams(0, -1, 1);
		secondary.setMarginStart(dp(8));
		buttons.addView(minimize, secondary);
		progress.addView(buttons, buttonParams());
		footer.addView(progress);

		result = stack();
		summary = line(14, Theme.text2);
		result.addView(summary, new LinearLayout.LayoutParams(-1, -2, 1));
		done = button(R.string.done);
		done.setOnClickListener(v -> dismiss());
		result.addView(done, buttonParams());
		result.setVisibility(View.INVISIBLE);
		footer.addView(result);
		column.addView(footer);
		sheet.add(column);
		sheet.locked().show();
	}

	private int dp(int size) { return Sheet.dp(a, size); }

	private LinearLayout stack() {
		LinearLayout layout = new LinearLayout(a);
		layout.setOrientation(LinearLayout.VERTICAL);
		return layout;
	}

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
		view.setLayoutParams(new FrameLayout.LayoutParams(-2, -2, Gravity.CENTER));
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
		if (finished) return;
		if (state.finished) {
			finished = true;
			if (state.success) complete(state.label);
			else {
				title.setCompoundDrawables(null, null, null, null);
				title.setText(state.heading);
				sub.setVisibility(View.GONE);
				bar.setVisibility(View.GONE);
				progress.setVisibility(View.GONE);
				summary.setText(state.label);
				if (!TextUtils.isEmpty(state.detail)) {
					TextView problems = line(12, Theme.hint);
					problems.setText(state.detail);
					result.addView(problems, 1);
				}
				done.setText(android.R.string.ok);
				result.setVisibility(View.VISIBLE);
			}
			return;
		}
		title.setText(state.heading);
		sub.setText(state.label);
		detail.setText(state.detail);
		bar.setIndeterminate(state.total < 0);
		if (state.total >= 0) bar.setProgress(state.percent());
		bytes.setVisibility(state.recipients ? View.GONE : View.VISIBLE);
		bytes.setText(state.byteLine(a));
		cancel.setEnabled(state.heading != R.string.send_cancelling);
		cancel.setAlpha(cancel.isEnabled() ? 1f : 0.55f);
	}

	private void complete(String label) {
		summary.setText(label);
		bar.setIndeterminate(false);
		bar.setProgress(100, column.isLaidOut());
		if (!column.isLaidOut() && TextUtils.isEmpty(sub.getText())) sub.setVisibility(View.GONE);
		crossfade(title, sent);
		crossfade(progress, result);
		column.postDelayed(close, 1000);
	}

	private void crossfade(View from, View to) {
		boolean animate = column.isLaidOut() && android.animation.ValueAnimator.areAnimatorsEnabled();
		to.setAlpha(animate ? 0f : 1f);
		to.setVisibility(View.VISIBLE);
		if (!animate) {
			from.setVisibility(View.INVISIBLE);
			return;
		}
		// Both layers stay measured. Start them on the same frame with no empty interval.
		from.animate().alpha(0f).setDuration(160).setInterpolator(Ui.STANDARD)
				.withEndAction(() -> from.setVisibility(View.INVISIBLE)).start();
		to.animate().alpha(1f).setDuration(160).setInterpolator(Ui.STANDARD).start();
	}

	void dismiss() {
		column.removeCallbacks(close);
		sheet.dismiss();
	}
}
