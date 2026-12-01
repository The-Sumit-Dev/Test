/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "window/window_account_switch_process.h"

#include "base/event_filter.h"
#include "core/application.h"
#include "countries/countries_instance.h"
#include "data/data_user.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "ui/controls/userpic_button.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/text/text.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/scroll_area.h"
#include "ui/widgets/shadow.h"
#include "styles/style_layers.h"
#include "styles/style_widgets.h"
#include "styles/style_window.h"

#include <QApplication>
#include <QKeyEvent>

namespace Window {
namespace {

constexpr auto kRowHeight = 52;
constexpr auto kHeaderHeight = 36;
constexpr auto kTitleHeight = 38;
constexpr auto kTableMinWidth = 640;
constexpr auto kTableMaxWidth = 820;
constexpr auto kColNumWidth = 36;
constexpr auto kColPhotoWidth = 52;
constexpr auto kColCountryWidth = 190;
constexpr auto kColCodeWidth = 76;
constexpr auto kCellGap = 10;
constexpr auto kOuterPadding = 16;

class AccountRowButton final : public Ui::AbstractButton {
public:
	AccountRowButton(
		QWidget *parent,
		int number,
		not_null<UserData*> user,
		bool isCurrent);

	[[nodiscard]] rpl::producer<> selectRequests() const;

	void setSelected(
		bool selected,
		anim::type animated = anim::type::normal);

private:
	void paintEvent(QPaintEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;

	int _number = 0;
	bool _isCurrent = false;
	bool _selected = false;

	Ui::Text::String _numberText;
	Ui::Text::String _nameText;
	Ui::Text::String _usernameText;
	Ui::Text::String _countryText;
	Ui::Text::String _codeText;

	rpl::event_stream<> _selectRequests;
	Ui::Animations::Simple _overAnimation;

};

AccountRowButton::AccountRowButton(
	QWidget *parent,
	int number,
	not_null<UserData*> user,
	bool isCurrent)
: AbstractButton(parent)
, _number(number)
, _isCurrent(isCurrent) {
	resize(kTableMinWidth, kRowHeight);

	const auto userpic = Ui::CreateChild<Ui::UserpicButton>(
		this,
		user,
		st::chatSwitchUserpicSublist);
	userpic->show();
	userpic->move(
		kCellGap + kColNumWidth + (kColPhotoWidth - userpic->width()) / 2,
		(kRowHeight - userpic->height()) / 2);
	userpic->setAttribute(Qt::WA_TransparentForMouseEvents);

	_numberText.setText(
		st::semiboldTextStyle,
		QString::number(_number));

	const auto name = user->name();
	_nameText.setText(
		st::semiboldTextStyle,
		name.isEmpty() ? u"Account"_q : name);

	const auto username = user->username();
	_usernameText.setText(
		st::defaultTextStyle,
		username.isEmpty() ? QString() : (u"@"_q + username));

	const auto phone = user->phone();
	const auto &countries = Countries::Instance();
	const auto iso2 = phone.isEmpty()
		? QString()
		: countries.countryISO2ByPhone(phone);
	const auto flag = iso2.isEmpty()
		? QString()
		: countries.flagEmojiByISO2(iso2);
	const auto countryName = iso2.isEmpty()
		? QString()
		: countries.countryNameByISO2(iso2);
	const auto countryDisplay = !countryName.isEmpty()
		? (!flag.isEmpty() ? (flag + u" "_q + countryName) : countryName)
		: u"—"_q;
	_countryText.setText(st::defaultTextStyle, countryDisplay);

	const auto code = phone.isEmpty()
		? QString()
		: Countries::ExtractPhoneCode(phone);
	_codeText.setText(
		st::semiboldTextStyle,
		code.isEmpty() ? u"—"_q : (u"+"_q + code));

	setCursor(style::cur_pointer);
	show();
}

rpl::producer<> AccountRowButton::selectRequests() const {
	return _selectRequests.events();
}

void AccountRowButton::setSelected(bool selected, anim::type animated) {
	if (_selected == selected) {
		if (animated == anim::type::instant) {
			_overAnimation.stop();
		}
		return;
	}
	_selected = selected;
	if (animated == anim::type::instant) {
		_overAnimation.stop();
		update();
	} else {
		_overAnimation.start(
			[=] { update(); },
			selected ? 0. : 1.,
			selected ? 1. : 0.,
			st::slideWrapDuration);
	}
}

void AccountRowButton::paintEvent(QPaintEvent *e) {
	auto p = Painter(this);
	const auto w = width();
	const auto h = height();

	const auto selected = _selected ? 1. : 0.;
	const auto selection = _overAnimation.value(selected);

	if (selection > 0.) {
		auto hq = PainterHighQualityEnabler(p);
		p.setOpacity(selection);
		p.setPen(Qt::NoPen);
		p.setBrush(st::windowBgOver);
		p.drawRoundedRect(
			QRectF(rect()).marginsRemoved({ 2., 2., 2., 2. }),
			st::boxRadius,
			st::boxRadius);

		const auto line = 2.;
		auto pen = st::defaultRoundCheckbox.bgActive->p;
		pen.setWidthF(line);
		p.setPen(pen);
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(
			QRectF(rect()).marginsRemoved({ 3., 3., 3., 3. }),
			st::boxRadius,
			st::boxRadius);
		p.setOpacity(1.);
	}

	// Subtle bottom row separator.
	p.fillRect(kCellGap, h - 1, w - 2 * kCellGap, 1, st::shadowFg);

	const auto textHeight = st::semiboldTextStyle.font->height;
	const auto textTop = (h - textHeight) / 2;

	// Column 1: Numbering.
	p.setPen(_isCurrent ? st::windowBgActive : st::windowSubTextFg);
	_numberText.draw(p, {
		.position = QPoint(kCellGap, textTop),
		.availableWidth = kColNumWidth,
		.align = style::al_center,
		.elisionLines = 1,
	});

	// Column 2: Profile photo is a child Ui::UserpicButton.
	const auto nameLeft = kCellGap + kColNumWidth + kColPhotoWidth + kCellGap;
	const auto rightColsWidth = kColCountryWidth + kColCodeWidth + 2 * kCellGap;
	const auto nameColWidth = std::max(60, w - nameLeft - rightColsWidth - kCellGap);

	// Column 3: Name and @username in one line.
	const auto nameWidth = _nameText.maxWidth();
	const auto hasUsername = !_usernameText.isEmpty();
	const auto space = hasUsername ? st::semiboldTextStyle.font->spacew : 0;
	const auto maxNameWidth = hasUsername
		? std::min(nameWidth, std::max(40, nameColWidth * 2 / 3))
		: nameColWidth;

	p.setPen(st::windowFg);
	_nameText.draw(p, {
		.position = QPoint(nameLeft, textTop),
		.availableWidth = maxNameWidth,
		.elisionLines = 1,
	});

	if (hasUsername) {
		const auto usedNameWidth = std::min(nameWidth, maxNameWidth);
		const auto usernameLeft = nameLeft + usedNameWidth + space;
		const auto usernameAvail = nameLeft + nameColWidth - usernameLeft;
		if (usernameAvail > 16) {
			p.setPen(st::windowSubTextFg);
			_usernameText.draw(p, {
				.position = QPoint(usernameLeft, textTop),
				.availableWidth = usernameAvail,
				.elisionLines = 1,
			});
		}
	}

	// Column 4: Country name with flag.
	const auto countryLeft = nameLeft + nameColWidth + kCellGap;
	p.setPen(st::windowFg);
	_countryText.draw(p, {
		.position = QPoint(countryLeft, textTop),
		.availableWidth = kColCountryWidth,
		.elisionLines = 1,
	});

	// Column 5: Country code.
	const auto codeLeft = countryLeft + kColCountryWidth + kCellGap;
	p.setPen(st::windowSubTextFg);
	_codeText.draw(p, {
		.position = QPoint(codeLeft, textTop),
		.availableWidth = kColCodeWidth - kCellGap,
		.align = style::al_right,
		.elisionLines = 1,
	});
}

void AccountRowButton::mouseMoveEvent(QMouseEvent *e) {
	if (!_selected) {
		_selectRequests.fire({});
	}
}

} // namespace

struct AccountSwitchProcess::Entry {
	not_null<Main::Account*> account;
	std::unique_ptr<AccountRowButton> button;
};

AccountSwitchProcess::AccountSwitchProcess(
	not_null<Ui::RpWidget*> geometry,
	not_null<Main::Account*> currentAccount)
: _widget(std::make_unique<Ui::RpWidget>(
	geometry->parentWidget() ? geometry->parentWidget() : geometry))
, _view(Ui::CreateChild<Ui::RpWidget>(_widget.get()))
, _bg(st::boxRadius, st::boxBg) {
	setupWidget(geometry);
	setupContent(currentAccount);
	setupView();
	setupEventFilter();
}

AccountSwitchProcess::~AccountSwitchProcess() = default;

rpl::producer<not_null<Main::Account*>> AccountSwitchProcess::chosen() const {
	return _chosen.events();
}

rpl::producer<> AccountSwitchProcess::closeRequests() const {
	return _closeRequests.events();
}

void AccountSwitchProcess::stepNext() {
	if (_entries.empty()) {
		return;
	}
	const auto next = (_selected < 0 || _selected + 1 >= int(_entries.size()))
		? 0
		: (_selected + 1);
	setSelected(next);
}

void AccountSwitchProcess::setSelected(int index) {
	if (_entries.empty() || index < 0 || index >= int(_entries.size())) {
		return;
	}
	if (_selected == index) {
		return;
	}
	if (_selected >= 0 && _selected < int(_entries.size())) {
		_entries[_selected].button->setSelected(false);
	}
	_selected = index;
	_entries[_selected].button->setSelected(true);

	if (_scroll) {
		const auto y = _selected * kRowHeight;
		_scroll->scrollToY(
			std::max(0, y - (_scroll->height() - kRowHeight) / 2));
	}
}

void AccountSwitchProcess::confirmSelected() {
	if (_selected >= 0 && _selected < int(_entries.size())) {
		_chosen.fire_copy(_entries[_selected].account);
	} else {
		_closeRequests.fire({});
	}
}

void AccountSwitchProcess::setupWidget(not_null<Ui::RpWidget*> geometry) {
	geometry->geometryValue(
	) | rpl::on_next([=](QRect value) {
		const auto parent = geometry->parentWidget();
		_widget->setGeometry((parent == _widget->parentWidget())
			? value
			: QRect(QPoint(), value.size()));
	}, _widget->lifetime());

	_widget->paintRequest() | rpl::on_next([=](QRect clip) {
		auto p = QPainter(_widget.get());
		p.fillRect(clip, st::layerBg);
	}, _widget->lifetime());

	_widget->events() | rpl::on_next([=](not_null<QEvent*> e) {
		if (e->type() == QEvent::MouseButtonPress) {
			crl::on_main(_widget.get(), [=] {
				_closeRequests.fire({});
			});
		}
	}, _widget->lifetime());

	_widget->setFocusPolicy(Qt::StrongFocus);
	_widget->show();
	_widget->raise();
	_widget->setFocus();
}

void AccountSwitchProcess::setupContent(not_null<Main::Account*> currentAccount) {
	_scroll = Ui::CreateChild<Ui::ScrollArea>(_view.get());
	_rowsContainer = _scroll->setOwnedWidget(
		object_ptr<Ui::RpWidget>(_scroll));
	_scroll->show();
	_rowsContainer->show();

	const auto find = [=](AccountRowButton *button) {
		return ranges::find(_entries, button, [](const Entry &entry) {
			return entry.button.get();
		});
	};

	auto number = 0;
	auto currentIndex = -1;
	for (const auto &account : Core::App().domain().orderedAccounts()) {
		if (!account->sessionExists()) {
			continue;
		}
		const auto user = account->session().user();
		const auto isCurrent = (account == currentAccount);
		if (isCurrent) {
			currentIndex = number;
		}
		++number;

		auto button = std::make_unique<AccountRowButton>(
			_rowsContainer,
			number,
			user,
			isCurrent);
		const auto raw = button.get();

		raw->selectRequests() | rpl::on_next([=] {
			const auto i = find(raw);
			if (i != end(_entries)) {
				setSelected(int(i - begin(_entries)));
			}
		}, raw->lifetime());

		raw->setClickedCallback([=] {
			_chosen.fire_copy(account);
		});

		_entries.push_back({ account, std::move(button) });
	}

	if (!_entries.empty()) {
		const auto initial = (_entries.size() > 1 && currentIndex >= 0)
			? ((currentIndex + 1) % int(_entries.size()))
			: 0;
		setSelected(initial);
	}
}

void AccountSwitchProcess::setupView() {
	_widget->sizeValue() | rpl::on_next([=](QSize size) {
		layout(size);
	}, _view->lifetime());
	_view->show();

	_view->paintRequest() | rpl::on_next([=](QRect clip) {
		if (_outer.isEmpty()) {
			return;
		}
		auto p = Painter(_view);
		p.translate(-_shadowed.topLeft());
		Ui::Shadow::paint(p, _outer, _view->width(), st::boxRoundShadow);
		_bg.paint(p, _outer);

		const auto contentLeft = _inner.x();
		const auto contentWidth = _inner.width();
		const auto titleTop = _inner.y();

		// Title bar.
		p.setPen(st::boxTitleFg);
		p.setFont(st::boxTitleFont);
		p.drawText(
			QRect(contentLeft + kCellGap, titleTop, contentWidth - 2 * kCellGap, kTitleHeight),
			Qt::AlignVCenter | Qt::AlignLeft,
			u"Switch Account"_q);

		p.setPen(st::windowSubTextFg);
		p.setFont(st::normalFont);
		p.drawText(
			QRect(contentLeft + kCellGap, titleTop, contentWidth - 2 * kCellGap, kTitleHeight),
			Qt::AlignVCenter | Qt::AlignRight,
			u"Tab / ↑↓ · Enter · Esc"_q);

		// Table header row.
		const auto headerTop = titleTop + kTitleHeight;
		p.fillRect(
			contentLeft,
			headerTop,
			contentWidth,
			kHeaderHeight,
			st::windowBgOver);
		p.fillRect(
			contentLeft,
			headerTop + kHeaderHeight - 1,
			contentWidth,
			1,
			st::shadowFg);

		p.setPen(st::windowSubTextFg);
		p.setFont(st::semiboldFont);
		p.drawText(
			QRect(contentLeft + kCellGap, headerTop, kColNumWidth, kHeaderHeight),
			Qt::AlignCenter,
			u"#"_q);

		const auto nameLeft = contentLeft + kCellGap + kColNumWidth + kColPhotoWidth + kCellGap;
		const auto rightColsWidth = kColCountryWidth + kColCodeWidth + 2 * kCellGap;
		const auto nameColWidth = std::max(60, contentWidth - (nameLeft - contentLeft) - rightColsWidth - kCellGap);
		p.drawText(
			QRect(nameLeft, headerTop, nameColWidth, kHeaderHeight),
			Qt::AlignVCenter | Qt::AlignLeft,
			u"Account"_q);

		const auto countryLeft = nameLeft + nameColWidth + kCellGap;
		p.drawText(
			QRect(countryLeft, headerTop, kColCountryWidth, kHeaderHeight),
			Qt::AlignVCenter | Qt::AlignLeft,
			u"Country"_q);

		const auto codeLeft = countryLeft + kColCountryWidth + kCellGap;
		p.drawText(
			QRect(codeLeft, headerTop, kColCodeWidth - kCellGap, kHeaderHeight),
			Qt::AlignVCenter | Qt::AlignRight,
			u"Code"_q);
	}, _view->lifetime());

	_view->events() | rpl::on_next([=](not_null<QEvent*> e) {
		if (e->type() == QEvent::MouseButtonPress) {
			e->accept();
		}
	}, _view->lifetime());
}

void AccountSwitchProcess::setupEventFilter() {
	base::install_event_filter(_widget.get(), qApp, [=](not_null<QEvent*> e) {
		if (!_widget->isVisible() || !_widget->window()->isActiveWindow()) {
			return base::EventFilterResult::Continue;
		}
		const auto type = e->type();
		if (type != QEvent::ShortcutOverride && type != QEvent::KeyPress) {
			return base::EventFilterResult::Continue;
		}
		const auto k = static_cast<QKeyEvent*>(e.get());
		const auto key = k->key();
		const auto modifiers = k->modifiers();

		const auto isNav = (key == Qt::Key_Tab)
			|| (key == Qt::Key_Backtab)
			|| (key == Qt::Key_Up)
			|| (key == Qt::Key_Down)
			|| (key == Qt::Key_Return)
			|| (key == Qt::Key_Enter)
			|| (key == Qt::Key_Escape)
			|| (key >= Qt::Key_1 && key <= Qt::Key_9 && modifiers == Qt::NoModifier);

		if (!isNav) {
			return base::EventFilterResult::Continue;
		}
		if (type == QEvent::ShortcutOverride) {
			e->accept();
			return base::EventFilterResult::Cancel;
		}

		if (key == Qt::Key_Escape) {
			_closeRequests.fire({});
		} else if (key == Qt::Key_Return || key == Qt::Key_Enter) {
			confirmSelected();
		} else if (key == Qt::Key_Down
			|| (key == Qt::Key_Tab && !(modifiers & Qt::ShiftModifier))) {
			stepNext();
		} else if (key == Qt::Key_Up
			|| key == Qt::Key_Backtab
			|| (key == Qt::Key_Tab && (modifiers & Qt::ShiftModifier))) {
			if (!_entries.empty()) {
				const auto prev = (_selected <= 0)
					? int(_entries.size()) - 1
					: (_selected - 1);
				setSelected(prev);
			}
		} else if (key >= Qt::Key_1 && key <= Qt::Key_9 && modifiers == Qt::NoModifier) {
			const auto idx = key - Qt::Key_1;
			if (idx >= 0 && idx < int(_entries.size())) {
				setSelected(idx);
				confirmSelected();
			}
		}
		return base::EventFilterResult::Cancel;
	});
}

void AccountSwitchProcess::layout(QSize size) {
	if (_entries.empty()) {
		_closeRequests.fire({});
		return;
	}
	const auto full = QRect(QPoint(), size);
	const auto maxOuterWidth = std::max(320, full.width() - 2 * st::chatSwitchMargins.left());
	const auto innerWidth = std::clamp(
		maxOuterWidth - 2 * kOuterPadding,
		std::min(kTableMinWidth, maxOuterWidth - 2 * kOuterPadding),
		kTableMaxWidth);

	const auto totalRowsHeight = int(_entries.size()) * kRowHeight;
	const auto maxOuterHeight = std::max(
		kTitleHeight + kHeaderHeight + kRowHeight + 2 * kOuterPadding,
		full.height() - 2 * st::chatSwitchMargins.top());
	const auto maxRowsHeight = std::max(
		kRowHeight,
		maxOuterHeight - 2 * kOuterPadding - kTitleHeight - kHeaderHeight);
	const auto shownRowsHeight = std::min(totalRowsHeight, maxRowsHeight);

	const auto innerHeight = kTitleHeight + kHeaderHeight + shownRowsHeight;

	_inner = QRect(
		(full.width() - innerWidth) / 2,
		(full.height() - innerHeight) / 2,
		innerWidth,
		innerHeight);
	_outer = _inner.marginsAdded(QMargins(
		kOuterPadding,
		kOuterPadding,
		kOuterPadding,
		kOuterPadding));
	_shadowed = _outer.marginsAdded(st::boxRoundShadow.extend);
	_view->setGeometry(_shadowed);

	const auto localInnerLeft = _inner.x() - _shadowed.x();
	const auto localInnerTop = _inner.y() - _shadowed.y();

	if (_scroll) {
		_scroll->setGeometry(
			localInnerLeft,
			localInnerTop + kTitleHeight + kHeaderHeight,
			innerWidth,
			shownRowsHeight);
	}
	if (_rowsContainer) {
		_rowsContainer->resize(innerWidth, totalRowsHeight);
		auto y = 0;
		for (const auto &entry : _entries) {
			entry.button->setGeometry(0, y, innerWidth, kRowHeight);
			y += kRowHeight;
		}
	}
}

rpl::lifetime &AccountSwitchProcess::lifetime() {
	return _lifetime;
}

} // namespace Window
