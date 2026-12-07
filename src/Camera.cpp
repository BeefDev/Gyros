#include "Camera.h"

#include <glm/gtc/matrix_transform.hpp>

namespace Gyros {

	// Inverse of the camera's world transform: transposed rotation, then the rotated negative position.
	glm::mat4 FreeCamera::GetView() const {
		glm::mat3 inverseRotation = glm::transpose(orientation);
		glm::mat4 view(inverseRotation);
		view[3] = glm::vec4(-(inverseRotation * position), 1.0f);
		return view;
	}

	glm::mat4 FreeCamera::GetProjection() const {
		return glm::perspective(verticalFov, aspectRatio, nearPlane, farPlane);
	}
}
