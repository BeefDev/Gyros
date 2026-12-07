#pragma once

#include "common.h"
#include "Event.h"

#include <glm/glm.hpp>

namespace Gyros {

	class FreeCamera {
	public:
		float aspectRatio, verticalFov, nearPlane, farPlane; // verticalFov in radians
		glm::vec3 position;
		glm::mat3 orientation; // columns: right, up, back (camera space -> world space)

		FreeCamera(const glm::vec3& position = glm::vec3(0.0f), const glm::mat3& orientation = glm::mat3(1.0f), float aspectRatio = 16.0f / 9.0f, float verticalFov = glm::radians(60.0f), float near = 0.1f, float far = 100.0f)
			: position(position), orientation(orientation), aspectRatio(aspectRatio), verticalFov(verticalFov), nearPlane(near), farPlane(far) {}

		glm::mat4 GetView() const;
		glm::mat4 GetProjection() const;
	};
}
