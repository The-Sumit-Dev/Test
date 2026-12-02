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
#include "info/profile/info_profile_badge.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "ui/controls/userpic_button.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/text/format_values.h"
#include "ui/text/text.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/scroll_area.h"
#include "ui/widgets/shadow.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_userpic_button.h"
#include "styles/style_widgets.h"
#include "styles/style_window.h"

#include <QApplication>
#include <QKeyEvent>

namespace Window {
namespace {

constexpr auto kMaxVisibleAccounts = 5;
constexpr auto kRowHeight = 62;
constexpr auto kAddRowHeight = 52;
constexpr auto kAddRowTopSkip = 12;
constexpr auto kTitleHeight = 44;
constexpr auto kCardMinWidth = 360;
constexpr auto kCardMaxWidth = 460;
constexpr auto kOuterPadding = 16;
constexpr auto kRowPadX = 12;
constexpr auto kAvatarGap = 12;
constexpr auto kPillGap = 10;
constexpr auto kPillHeight = 28;
constexpr auto kPillPadX = 10;
constexpr auto kAddIconSize = 32;
constexpr auto kAddIconRadius = 8;

void PaintSelectionHighlight(Painter &p, const QRect &rect, qreal selection) {
	if (selection <= 0.) {
		return;
	}
	auto hq = PainterHighQualityEnabler(p);
	p.setOpacity(selection);
	p.setPen(Qt::NoPen);
	p.setBrush(st::windowBgOver);
	const auto bgRect = QRectF(rect).marginsRemoved({ 1., 2., 1., 2. });
	p.drawRoundedRect(bgRect, st::boxRadius, st::boxRadius);

	auto pen = st::defaultRoundCheckbox.bgActive->p;
	pen.setWidthF(1.5);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);
	const auto borderRect = QRectF(rect).marginsRemoved({ 2., 3., 2., 3. });
	p.drawRoundedRect(borderRect, st::boxRadius, st::boxRadius);
	p.setOpacity(1.);
}

class AccountRowButton final : public Ui::AbstractButton {
public:
	AccountRowButton(
		QWidget *parent,
		not_null<UserData*> user,
		bool isCurrent,
		bool showBottomDivider);

	[[nodiscard]] rpl::producer<> selectRequests() const;

	void setSelected(
		bool selected,
		anim::type animated = anim::type::normal);

protected:
	void resizeEvent(QResizeEvent *e) override;

private:
	void paintEvent(QPaintEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void updateBadgeGeometry();

	bool _isCurrent = false;
	bool _showBottomDivider = false;
	bool _selected = false;

	not_null<Ui::UserpicButton*> _userpic;
	Info::Profile::Badge _badge;
	Ui::Text::String _nameText;
	Ui::Text::String _subText;
	Ui::Text::String _pillText;

	rpl::event_stream<> _selectRequests;
	Ui::Animations::Simple _overAnimation;

};

class AddAccountButton final : public Ui::AbstractButton {
public:
	explicit AddAccountButton(QWidget *parent);

	[[nodiscard]] rpl::producer<> selectRequests() const;

	void setSelected(
		bool selected,
		anim::type animated = anim::type::normal);

private:
	void paintEvent(QPaintEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;

	bool _selected = false;
	Ui::Text::String _label;
	rpl::event_stream<> _selectRequests;
	Ui::Animations::Simple _overAnimation;

};

AccountRowButton::AccountRowButton(
	QWidget *parent,
	not_null<UserData*> user,
	bool isCurrent,
	bool showBottomDivider)
: AbstractButton(parent)
, _isCurrent(isCurrent)
, _showBottomDivider(showBottomDivider)
, _userpic(Ui::CreateChild<Ui::UserpicButton>(
	this,
	user,
	st::chatSwitchUserpicSublist))
, _badge(
	this,
	st::settingsInfoPeerBadge,
	&user->session(),
	Info::Profile::BadgeContentForPeer(user),
	nullptr,
	[] { return false; },
	0,
	Info::Profile::BadgeType::Premium) {
	resize(kCardMaxWidth, kRowHeight);

	_userpic->show();
	_userpic->move(kRowPadX, (kRowHeight - _userpic->height()) / 2);
	_userpic->setAttribute(Qt::WA_TransparentForMouseEvents);

	const auto name = user->name();
	_nameText.setText(
		st::semiboldTextStyle,
		name.isEmpty() ? u"Account"_q : name);

	const auto username = user->username();
	const auto phone = user->phone();
	const auto sub = !username.isEmpty()
		? (u"@"_q + username)
		: !phone.isEmpty()
		? Ui::FormatPhone(phone)
		: QString();
	if (!sub.isEmpty()) {
		_subText.setText(st::defaultTextStyle, sub);
	}

	if (!phone.isEmpty()) {
		const auto &countries = Countries::Instance();
		const auto iso2 = countries.countryISO2ByPhone(phone);
		const auto flag = iso2.isEmpty()
			? QString()
			: countries.flagEmojiByISO2(iso2);
		const auto code = Countries::ExtractPhoneCode(phone);
		if (!flag.isEmpty() || !code.isEmpty()) {
			const auto text = (!flag.isEmpty() && !code.isEmpty())
				? (flag + u" +"_q + code)
				: !code.isEmpty()
				? (u"+"_q + code)
				: flag;
			_pillText.setText(st::semiboldTextStyle, text);
		}
	}

	_badge.updated() | rpl::on_next([=] {
		updateBadgeGeometry();
		update();
	}, lifetime());
	updateBadgeGeometry();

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

void AccountRowButton::resizeEvent(QResizeEvent *e) {
	AbstractButton::resizeEvent(e);
	updateBadgeGeometry();
}

void AccountRowButton::updateBadgeGeometry() {
	const auto badgeWidget = _badge.widget();
	if (!badgeWidget) {
		return;
	}
	const auto w = width();
	const auto h = height();
	const auto pillWidth = _pillText.isEmpty()
		? 0
		: (_pillText.maxWidth() + 2 * kPillPadX);
	const auto nameLeft = kRowPadX + _userpic->width() + kAvatarGap;
	const auto rightReserved = kRowPadX
		+ (pillWidth > 0 ? (pillWidth + kPillGap) : 0);
	const auto middleWidth = std::max(40, w - nameLeft - rightReserved);
	const auto badgeWidth = badgeWidget->width();
	const auto nameGap = st::semiboldFont->spacew / 2;
	const auto maxNameWidth = std::max(
		20,
		middleWidth - badgeWidth - nameGap);
	const auto usedNameWidth = std::min(_nameText.maxWidth(), maxNameWidth);

	const auto nameHeight = st::semiboldTextStyle.font->height;
	const auto subHeight = _subText.isEmpty()
		? 0
		: st::defaultTextStyle.font->height;
	const auto totalTextHeight = nameHeight + (subHeight > 0 ? (2 + subHeight) : 0);
	const auto nameTop = (h - totalTextHeight) / 2;

	_badge.move(
		nameLeft + usedNameWidth + nameGap,
		nameTop,
		nameTop + nameHeight);
}

void AccountRowButton::paintEvent(QPaintEvent *e) {
	auto p = Painter(this);
	const auto w = width();
	const auto h = height();

	const auto selection = _overAnimation.value(_selected ? 1. : 0.);
	PaintSelectionHighlight(p, rect(), selection);

	if (_showBottomDivider && selection <= 0.1) {
		p.fillRect(kRowPadX, h - 1, w - 2 * kRowPadX, 1, st::shadowFg);
	}

	const auto pillWidth = _pillText.isEmpty()
		? 0
		: (_pillText.maxWidth() + 2 * kPillPadX);
	const auto nameLeft = kRowPadX + _userpic->width() + kAvatarGap;
	const auto rightReserved = kRowPadX
		+ (pillWidth > 0 ? (pillWidth + kPillGap) : 0);
	const auto middleWidth = std::max(40, w - nameLeft - rightReserved);

	const auto badgeWidth = _badge.widget()
		? (_badge.widget()->width() + st::semiboldFont->spacew / 2)
		: 0;
	const auto nameAvail = std::max(20, middleWidth - badgeWidth);

	const auto nameHeight = st::semiboldTextStyle.font->height;
	const auto subHeight = _subText.isEmpty()
		? 0
		: st::defaultTextStyle.font->height;
	const auto totalTextHeight = nameHeight + (subHeight > 0 ? (2 + subHeight) : 0);
	const auto nameTop = (h - totalTextHeight) / 2;

	p.setPen(st::windowFg);
	_nameText.draw(p, {
		.position = QPoint(nameLeft, nameTop),
		.availableWidth = nameAvail,
		.elisionLines = 1,
	});

	if (subHeight > 0) {
		p.setPen(_isCurrent ? st::windowActiveTextFg : st::windowSubTextFg);
		_subText.draw(p, {
			.position = QPoint(nameLeft, nameTop + nameHeight + 2),
			.availableWidth = middleWidth,
			.elisionLines = 1,
		});
	}

	if (pillWidth > 0) {
		const auto pillLeft = w - kRowPadX - pillWidth;
		const auto pillTop = (h - kPillHeight) / 2;
		const auto pillRect = QRectF(pillLeft, pillTop, pillWidth, kPillHeight);
		{
			auto hq = PainterHighQualityEnabler(p);
			p.setPen(st::shadowFg);
			p.setBrush(st::windowBgOver);
			p.drawRoundedRect(pillRect, kPillHeight / 2., kPillHeight / 2.);
		}
		p.setPen(st::windowFg);
		const auto textTop = pillTop
			+ (kPillHeight - st::semiboldTextStyle.font->height) / 2;
		_pillText.draw(p, {
			.position = QPoint(pillLeft + kPillPadX, textTop),
			.availableWidth = pillWidth - 2 * kPillPadX,
			.align = style::al_center,
			.elisionLines = 1,
		});
	}
}

void AccountRowButton::mouseMoveEvent(QMouseEvent *e) {
	if (!_selected) {
		_selectRequests.fire({});
	}
}

AddAccountButton::AddAccountButton(QWidget *parent)
: AbstractButton(parent) {
	resize(kCardMaxWidth, kAddRowHeight);
	_label.setText(st::semiboldTextStyle, tr::lng_menu_add_account(tr::now));
	setCursor(style::cur_pointer);
	show();
}

rpl::producer<> AddAccountButton::selectRequests() const {
	return _selectRequests.events();
}

void AddAccountButton::setSelected(bool selected, anim::type animated) {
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

void AddAccountButton::paintEvent(QPaintEvent *e) {
	auto p = Painter(this);
	const auto w = width();
	const auto h = height();

	const auto selection = _overAnimation.value(_selected ? 1. : 0.);
	PaintSelectionHighlight(p, rect(), selection);

	const auto iconLeft = kRowPadX + (st::chatSwitchUserpicSublist.size.width() - kAddIconSize) / 2;
	const auto iconTop = (h - kAddIconSize) / 2;
	const auto iconRect = QRectF(iconLeft, iconTop, kAddIconSize, kAddIconSize);
	{
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(st::windowBgOver);
		p.drawRoundedRect(iconRect, kAddIconRadius, kAddIconRadius);

		auto pen = st::lightButtonFg->p;
		pen.setWidthF(2.);
		pen.setCapStyle(Qt::RoundCap);
		p.setPen(pen);
		const auto cx = iconRect.center().x();
		const auto cy = iconRect.center().y();
		const auto arm = 5.5;
		p.drawLine(QPointF(cx - arm, cy), QPointF(cx + arm, cy));
		p.drawLine(QPointF(cx, cy - arm), QPointF(cx, cy + arm));
	}

	const auto labelLeft = kRowPadX + st::chatSwitchUserpicSublist.size.width() + kAvatarGap;
	const auto labelTop = (h - st::semiboldTextStyle.font->height) / 2;
	p.setPen(st::lightButtonFg);
	_label.draw(p, {
		.position = QPoint(labelLeft, labelTop),
		.availableWidth = std::max(40, w - labelLeft - kRowPadX),
		.elisionLines = 1,
	});
}

void AddAccountButton::mouseMoveEvent(QMouseEvent *e) {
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

rpl::producer<> AccountSwitchProcess::addAccountRequests() const {
	return _addAccountRequests.events();
}

rpl::producer<> AccountSwitchProcess::closeRequests() const {
	return _closeRequests.events();
}

void AccountSwitchProcess::stepNext() {
	const auto totalCount = int(_entries.size()) + 1; // +1 for Add Account.
	const auto next = (_selected < 0 || _selected + 1 >= totalCount)
		? 0
		: (_selected + 1);
	setSelected(next);
}

void AccountSwitchProcess::setSelected(int index) {
	const auto totalCount = int(_entries.size()) + 1;
	if (index < 0 || index >= totalCount || _selected == index) {
		return;
	}
	if (_selected >= 0 && _selected < int(_entries.size())) {
		_entries[_selected].button->setSelected(false);
	} else if (_selected == int(_entries.size()) && _addButton) {
		static_cast<AddAccountButton*>(_addButton)->setSelected(false);
	}

	_selected = index;

	if (_selected < int(_entries.size())) {
		_entries[_selected].button->setSelected(true);
		if (_scroll) {
			const auto y = _selected * kRowHeight;
			const auto top = _scroll->scrollTop();
			const auto bottom = top + _scroll->height();
			if (y < top) {
				_scroll->scrollToY(y);
			} else if (y + kRowHeight > bottom) {
				_scroll->scrollToY(y + kRowHeight - _scroll->height());
			}
		}
	} else if (_addButton) {
		static_cast<AddAccountButton*>(_addButton)->setSelected(true);
	}
}

void AccountSwitchProcess::confirmSelected() {
	if (_selected >= 0 && _selected < int(_entries.size())) {
		_chosen.fire_copy(_entries[_selected].account);
	} else if (_selected == int(_entries.size())) {
		_addAccountRequests.fire({});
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
	_closeButton = Ui::CreateChild<Ui::IconButton>(_view.get(), st::boxTitleClose);
	_closeButton->setClickedCallback([=] {
		_closeRequests.fire({});
	});
	_closeButton->show();

	_scroll = Ui::CreateChild<Ui::ScrollArea>(_view.get());
	_rowsContainer = _scroll->setOwnedWidget(
		object_ptr<Ui::RpWidget>(_scroll));
	_scroll->show();
	_rowsContainer->show();

	auto accounts = std::vector<not_null<Main::Account*>>();
	for (const auto &account : Core::App().domain().orderedAccounts()) {
		if (account->sessionExists()) {
			accounts.push_back(account);
		}
	}

	const auto find = [=](AccountRowButton *button) {
		return ranges::find(_entries, button, [](const Entry &entry) {
			return entry.button.get();
		});
	};

	auto currentIndex = -1;
	for (auto idx = 0; idx < int(accounts.size()); ++idx) {
		const auto account = accounts[idx];
		const auto user = account->session().user();
		const auto isCurrent = (account == currentAccount);
		if (isCurrent) {
			currentIndex = idx;
		}
		const auto showDivider = (idx + 1 < int(accounts.size()));
		auto button = std::make_unique<AccountRowButton>(
			_rowsContainer,
			user,
			isCurrent,
			showDivider);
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

	const auto addBtn = Ui::CreateChild<AddAccountButton>(_view.get());
	_addButton = addBtn;
	addBtn->selectRequests() | rpl::on_next([=] {
		setSelected(int(_entries.size()));
	}, addBtn->lifetime());
	addBtn->setClickedCallback([=] {
		_addAccountRequests.fire({});
	});

	if (!_entries.empty()) {
		const auto initial = (_entries.size() > 1 && currentIndex >= 0)
			? ((currentIndex + 1) % int(_entries.size()))
			: 0;
		setSelected(initial);
	} else {
		setSelected(0);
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

		{
			auto hq = PainterHighQualityEnabler(p);
			p.setPen(st::shadowFg);
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(
				QRectF(_outer).marginsRemoved({ 0.5, 0.5, 0.5, 0.5 }),
				st::boxRadius,
				st::boxRadius);
		}

		const auto contentLeft = _inner.x();
		const auto contentWidth = _inner.width();
		const auto titleTop = _inner.y();

		const auto closeReserve = _closeButton ? _closeButton->width() : 0;
		p.setPen(st::boxTitleFg);
		p.setFont(st::boxTitleFont);
		p.drawText(
			QRect(
				contentLeft + kRowPadX,
				titleTop,
				std::max(60, contentWidth - 2 * kRowPadX - closeReserve),
				kTitleHeight),
			Qt::AlignVCenter | Qt::AlignLeft,
			u"Switch Account"_q);

		if (_addButton && _scroll) {
			const auto sepY = titleTop
				+ kTitleHeight
				+ _scroll->height()
				+ (kAddRowTopSkip / 2);
			p.fillRect(
				contentLeft + kRowPadX,
				sepY,
				contentWidth - 2 * kRowPadX,
				1,
				st::shadowFg);
		}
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

		const auto totalCount = int(_entries.size()) + 1;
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
			const auto prev = (_selected <= 0)
				? (totalCount - 1)
				: (_selected - 1);
			setSelected(prev);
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
	const auto full = QRect(QPoint(), size);
	const auto maxOuterWidth = std::max(
		300,
		full.width() - 2 * st::chatSwitchMargins.left());
	const auto innerWidth = std::clamp(
		maxOuterWidth - 2 * kOuterPadding,
		std::min(kCardMinWidth, maxOuterWidth - 2 * kOuterPadding),
		kCardMaxWidth);

	const auto totalRowsHeight = int(_entries.size()) * kRowHeight;
	const auto visibleRows = std::min(int(_entries.size()), kMaxVisibleAccounts);
	const auto desiredRowsHeight = visibleRows * kRowHeight;
	const auto maxOuterHeight = std::max(
		kTitleHeight + kAddRowTopSkip + kAddRowHeight + 2 * kOuterPadding,
		full.height() - 2 * st::chatSwitchMargins.top());
	const auto maxRowsHeight = std::max(
		0,
		maxOuterHeight - 2 * kOuterPadding - kTitleHeight - kAddRowTopSkip - kAddRowHeight);
	const auto shownRowsHeight = std::min(desiredRowsHeight, maxRowsHeight);

	const auto innerHeight = kTitleHeight
		+ shownRowsHeight
		+ kAddRowTopSkip
		+ kAddRowHeight;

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

	if (_closeButton) {
		_closeButton->move(
			localInnerLeft + innerWidth - _closeButton->width(),
			localInnerTop + (kTitleHeight - _closeButton->height()) / 2);
	}
	if (_scroll) {
		_scroll->setGeometry(
			localInnerLeft,
			localInnerTop + kTitleHeight,
			innerWidth,
			shownRowsHeight);
		_scroll->setVisible(shownRowsHeight > 0);
	}
	if (_rowsContainer) {
		_rowsContainer->resize(innerWidth, totalRowsHeight);
		auto y = 0;
		for (const auto &entry : _entries) {
			entry.button->setGeometry(0, y, innerWidth, kRowHeight);
			y += kRowHeight;
		}
	}
	if (_addButton) {
		_addButton->setGeometry(
			localInnerLeft,
			localInnerTop + kTitleHeight + shownRowsHeight + kAddRowTopSkip,
			innerWidth,
			kAddRowHeight);
	}
}

rpl::lifetime &AccountSwitchProcess::lifetime() {
	return _lifetime;
}

} // namespace Window
