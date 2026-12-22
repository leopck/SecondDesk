#include "print_relay.h"
#include "sha256.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#endif

namespace {
#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << "CHECK failed at line " << __LINE__ << ": " #condition "\n"; \
        std::exit(1); \
    } \
} while (false)

using namespace std::chrono_literals;
using seconddesk::printrelay::ReceiveStatus;

std::vector<std::uint8_t> bytes(const std::string& text) {
    return std::vector<std::uint8_t>(text.begin(), text.end());
}

void transmit(std::uint16_t port, const std::vector<std::uint8_t>& frame) {
    std::string error;
    auto socket = seconddesk::printrelay::connectRelay("127.0.0.1", port, error);
    CHECK(socket != seconddesk::printrelay::kInvalidSocket);
    CHECK(seconddesk::printrelay::sendAll(socket, frame.data(), frame.size(), error));
    seconddesk::printrelay::closeRelaySocket(socket);
}

} // namespace

int main() {
#ifdef _WIN32
    WSADATA data{};
    CHECK(WSAStartup(MAKEWORD(2, 2), &data) == 0);
#endif
    const auto output = std::filesystem::temp_directory_path() /
        ("seconddesk-print-test-" + std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(output);
    seconddesk::printrelay::PrintReceiverConfig config;
    config.outputDirectory = output;
    config.token = "print-secret";
    seconddesk::printrelay::PrintReceiver receiver(config);
    std::string error;
    CHECK(receiver.start(error));

    const std::vector<std::uint8_t> pdf = bytes(
        "%PDF-1.4\n1 0 obj<</Type/Catalog>>endobj\n%%EOF\n");
    auto socket = seconddesk::printrelay::connectRelay("127.0.0.1", receiver.port(), error);
    CHECK(socket != seconddesk::printrelay::kInvalidSocket);
    CHECK(seconddesk::printrelay::sendPdf(socket, "print-secret", pdf, error));
    seconddesk::printrelay::closeRelaySocket(socket);
    CHECK(receiver.waitForProcessed(1, 3s));
    CHECK(receiver.lastStatus() == ReceiveStatus::Received);
    std::size_t pdfFiles = 0;
    for (const auto& item : std::filesystem::directory_iterator(output)) {
        if (item.path().extension() == ".pdf") {
            ++pdfFiles;
        }
    }
    CHECK(pdfFiles == 1);

    auto corrupted = seconddesk::printrelay::encodePdfFrame("print-secret", pdf,
                                                             seconddesk::sha256(pdf));
    corrupted[20] ^= 0x01U;
    transmit(receiver.port(), corrupted);
    CHECK(receiver.waitForProcessed(2, 3s));
    CHECK(receiver.lastStatus() == ReceiveStatus::DigestMismatch);

    const auto notPdf = bytes("plain text, not a PDF\n");
    transmit(receiver.port(), seconddesk::printrelay::encodePdfFrame(
        "print-secret", notPdf, seconddesk::sha256(notPdf)));
    CHECK(receiver.waitForProcessed(3, 3s));
    CHECK(receiver.lastStatus() == ReceiveStatus::NotPdf);

    transmit(receiver.port(), seconddesk::printrelay::encodePdfFrame(
        "wrong-token", pdf, seconddesk::sha256(pdf)));
    CHECK(receiver.waitForProcessed(4, 3s));
    CHECK(receiver.lastStatus() == ReceiveStatus::BadToken);

    pdfFiles = 0;
    for (const auto& item : std::filesystem::directory_iterator(output)) {
        if (item.path().extension() == ".pdf") {
            ++pdfFiles;
        }
    }
    CHECK(pdfFiles == 1);
    receiver.stop();
    std::filesystem::remove_all(output);
#ifdef _WIN32
    WSACleanup();
#endif
    std::cout << "Print relay tests passed\n";
    return 0;
}
