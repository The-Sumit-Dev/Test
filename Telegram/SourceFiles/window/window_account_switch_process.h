/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "ui/round_rect.h"

namespace Main {
class Account;
} // namespace Main

namespace Ui {
class IconButton;
class RpWidget;
class ScrollArea;
} // namespace Ui

namespace Window {

class AccountSwitchProcess final {
public:
	AccountSwitchProcess(
		not_null<Ui::RpWidget*> geometry,
		not_null<Main::Account*> currentAccount);
	~AccountSwitchProcess();

	[[nodiscard]] rpl::producer<not_null<Main::Account*>> chosen() const;
	[[nodiscard]] rpl::producer<> addAccountRequests() const;
	[[nodiscard]] rpl::producer<> closeRequests() const;

	void stepNext();

	[[nodiscard]] rpl::lifetime &lifetime();

private:
	struct Entry;

	void setupWidget(not_null<Ui::RpWidget*> geometry);
	void setupContent(not_null<Main::Account*> currentAccount);
	void setupView();
	void setupEventFilter();

	void layout(QSize size);
	void setSelected(int index);
	void confirmSelected();

	const std::unique_ptr<Ui::RpWidget> _widget;
	const not_null<Ui::RpWidget*> _view;
	Ui::IconButton *_closeButton = nullptr;
	Ui::ScrollArea *_scroll = nullptr;
	Ui::RpWidget *_rowsContainer = nullptr;
	Ui::RpWidget *_addButton = nullptr;

	QRect _shadowed;
	QRect _outer;
	QRect _inner;
	Ui::RoundRect _bg;

	std::vector<Entry> _entries;
	int _selected = -1;

	rpl::event_stream<not_null<Main::Account*>> _chosen;
	rpl::event_stream<> _addAccountRequests;
	rpl::event_stream<> _closeRequests;

	rpl::lifetime _lifetime;

};

} // namespace Window
