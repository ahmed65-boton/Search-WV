#![windows_subsystem = "windows"]

use iced::{Element, Length, Subscription};
use iced::widget::{button, text_input};
use iced_servo::{
    ServoRuntime,
    ServoWebViewController,
    WebViewConfig,
    frame
};

struct Browser {
    web: ServoWebViewController,
    runtime: ServoRuntime,
    address: String,
    current: String,
}

#[derive(Debug, Clone)]
enum Message {
    Tick,
    Back,
    Forward,
    Reload,
    Address(String),
    Navigate,
}

fn valid_url(input: &str) -> Option<String> {
    let parsed = url::Url::parse(input).ok()?;

    match parsed.scheme() {
        "http" | "https" => {
            if parsed.host_str().is_some() {
                Some(parsed.to_string())
            } else {
                None
            }
        }
        _ => None,
    }
}

fn start() -> Browser {
    let initial = std::env::args()
        .nth(1)
        .and_then(|s| valid_url(&s))
        .unwrap_or_else(|| "https://servo.org/".to_owned());

    let runtime = ServoRuntime::new(
        dpi::PhysicalSize::new(1024, 768)
    ).expect("Cannot initialize libservo");

    let web = ServoWebViewController::new(
        &runtime,
        WebViewConfig::default().url(initial.clone()),
        1.0,
    ).expect("Cannot create Servo WebView");

    web.activate();

    Browser {
        runtime,
        web,
        address: initial.clone(),
        current: initial,
    }
}

fn update(state: &mut Browser, message: Message) {
    match message {
        Message::Tick => {
            state.web.tick();

            if let Some(url) = state.web.url() {
                if url != state.current {
                    state.current = url.clone();
                    state.address = url;
                }
            }
        }

        Message::Back => {
            state.web.go_back();
        }

        Message::Forward => {
            state.web.go_forward();
        }

        Message::Reload => {
            state.web.reload();
        }

        Message::Address(value) => {
            state.address = value;
        }

        Message::Navigate => {
            let input = state.address.trim();

            let candidate = if input.contains("://") {
                input.to_string()
            } else if input.contains(' ') || !input.contains('.') {
                let mut search =
                    url::Url::parse("https://www.google.com/search")
                        .expect("Invalid search URL");

                search.query_pairs_mut().append_pair("q", input);
                search.to_string()
            } else {
                format!("https://{}", input)
            };

            if let Some(url) = valid_url(&candidate) {
                if state.web.navigate(&url).is_ok() {
                    state.address = url;
                }
            }
        }
    }
}

fn view(state: &Browser) -> Element<'_, Message> {
    let bar = iced::widget::row![
        button("<").on_press(Message::Back),
        button(">").on_press(Message::Forward),
        button("Reload").on_press(Message::Reload),
        text_input("Search or enter address", &state.address)
            .on_input(Message::Address)
            .on_submit(Message::Navigate)
            .width(Length::Fill),
        button("Go").on_press(Message::Navigate),
    ]
    .spacing(5)
    .padding(5);

    iced::widget::column![
        bar,
        frame(&state.web)
            .width(Length::Fill)
            .height(Length::Fill)
    ]
    .width(Length::Fill)
    .height(Length::Fill)
    .into()
}

fn subscription(state: &Browser) -> Subscription<Message> {
    state.runtime.subscription().map(|_| Message::Tick)
}

fn main() -> iced::Result {
    iced::application(start, update, view)
        .subscription(subscription)
        .theme(|_: &Browser| iced::Theme::Dark)
        .run()
}