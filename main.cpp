#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <filesystem>
#include <nlohmann/json_fwd.hpp>
#include <ostream>
#include <string>
#include <sys/poll.h>
#include <unistd.h>
#include <sstream>
#include <algorithm>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <vector>

#include <nlohmann/json.hpp>

struct Node {
	std::string name {};
	std::string title {};
	std::chrono::steady_clock::duration total {};
};

uint_fast8_t ensure_hyprland_running(const char* instance_sign, const char* rt_dir, const std::string& socket_path) {
	if(instance_sign == nullptr || rt_dir == nullptr) return 1;
	if(std::filesystem::exists(socket_path) && std::filesystem::is_socket(socket_path)) return 0;
	return 1;
}

void save(const std::vector<Node>& n_vec, const char* file_path) {
	nlohmann::json j;
    	for(const Node& n : n_vec) {
		j[n.name]["duration"] = std::chrono::duration_cast<std::chrono::seconds>(n.total).count();
		j[n.name]["title"] = n.title;
    	}
	std::ofstream f_w(file_path);
    	if(!f_w.is_open()) {
        	std::cerr << "couldnt write to file" << std::endl;
        	return;
    	}
    	f_w << j.dump(4);
}

int main() {
	const char* instance_sign = std::getenv("HYPRLAND_INSTANCE_SIGNATURE");
	const char* rt_dir = std::getenv("XDG_RUNTIME_DIR");
	const std::string socket_path = (std::string)rt_dir + "/hypr/" + instance_sign + "/.socket2.sock";
	const uint_fast8_t is_hyprland_running = ensure_hyprland_running(instance_sign, rt_dir, socket_path);
	
	if(is_hyprland_running != 0) {
		std::cerr << "couldn't reach hyprland. is it running?";
		return 1;
	} else {
		std::cout << "hyprland is running" << std::endl;
	}

	/* 
	 * here we need 3 things --- 3 params; AF_UNIX, SOCK_STREAM and "0"
	 * @param AF_UNIX: AdressFamily_Unix, this is the adress family were going to use coz were going to "talk" to hyprland if that makes sense
	 * @param SOCK_STREAM: this is the socket type, were using SOCK_STREAM coz its good for hyprland
	 * @param 0: this is the protocol were going to use coz 0 is the only one for AF_UNIX + SOCK_STREAM 
	 */
	const int f_desc = socket(AF_UNIX, SOCK_STREAM, 0);
	if(f_desc == -1) {
		perror("socket");
		return 1;
	}
	sockaddr_un addr{};
	addr.sun_family = AF_UNIX;
	strncpy(addr.sun_path, socket_path.c_str(), sizeof(addr.sun_path) - 1);

	if(connect(f_desc, (sockaddr*)&addr, sizeof(addr)) == -1) {
		perror("connect");
		return 1;
	} else {
		std::cout << "connected" << std::endl;
	}

	char buf[4096];
	
	std::vector<Node> n_vec;

	int_fast16_t active = -1;
	auto start = std::chrono::steady_clock::now();
	auto last_save = std::chrono::steady_clock::now();

	while(true) {
		std::vector<std::string> vec;
		pollfd pfd{.fd = f_desc, .events = POLLIN};
		int r = poll(&pfd, 1, 60'000);
		if(r < 0 ) {
			perror("poll");
			break;
		}
		if(r > 0) {
			ssize_t n = read(f_desc, buf, sizeof(buf));
			if(n <= 0) {
				perror("read");
				break;
			}
			std::istringstream ss(std::string(buf, n));
			std::string line;
			while(std::getline(ss, line)) vec.push_back(line);
			for(const auto& str : vec) {
				const size_t dgts_pos = str.find(">>");
				if(str.substr(0, dgts_pos) != "activewindow") continue;
				if(dgts_pos != std::string::npos) 
				{ 
					const std::string ap_p_title = str.substr(dgts_pos + 2); const size_t cm_pos = ap_p_title.find(",");
					if(cm_pos != std::string::npos) 
					{
						const std::string ap_name = ap_p_title.substr(0, cm_pos); const std::string ap_title=ap_p_title.substr(cm_pos+1);
						const auto it = std::find_if(n_vec.begin(), n_vec.end(), [&](const Node& n){
								return n.name == ap_name && n.title == ap_title;
								});
						int_fast16_t idx {};
						if(it == n_vec.end()) {
							n_vec.push_back(Node{.name = ap_name, .title = ap_title});
							idx = n_vec.size() - 1;
						} else {
							idx = it - n_vec.begin();
						}

						const auto now = std::chrono::steady_clock::now();
						if(active != -1) {
							n_vec[active].total += now - start;
						}
						start = now;
						active = idx;
					}
				}
			}

			for(const auto& n : n_vec) {
				std::cout << "name: " << n.name << " - title: " << n.title << "duration:" << 
					std::chrono::duration_cast<std::chrono::seconds>(n.total).count() << std::endl;
			}
		}

		const auto now = std::chrono::steady_clock::now();
		if(now - last_save >= std::chrono::minutes(1)) {
			if(active != -1) {
				n_vec[active].total += now - start;
				start = now;
			}
			save(n_vec, "data.json");
			last_save = now;
		}
	}
	return 0;
}
