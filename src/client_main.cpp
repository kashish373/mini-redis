#include <iostream>
#include <string>

#include "client.hpp"
#include "command_processor.hpp"
#include "parse_number.hpp"

int main(int argc, char** argv) {
    try {
        const auto port =
            static_cast<std::uint16_t>(argc > 1 ? parseNumber("port", argv[1], 1, 65535) : 6380);
        Client client(port);
        std::cout << "Connected. Try: SET name Kashish   (QUIT to leave)\n";

        std::string line;
        while (std::cout << "> " << std::flush && std::getline(std::cin, line)) {
            const std::string reply = client.send(line);
            std::cout << reply << '\n';
            if (reply == CommandProcessor::kGoodbye) {
                break;
            }
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << '\n';
        return 1;
    }
}
