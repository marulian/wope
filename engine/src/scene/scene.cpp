#include "wope/scene/scene.hpp"

#include <utility>

namespace wope {

Scene::Scene(std::string name) : name_(std::move(name)) {}

}  // namespace wope
