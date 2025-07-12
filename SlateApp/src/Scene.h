#pragma once

#include <glm/glm.hpp>
#include <vector>

struct alignas(16) Material
{
    glm::vec3 Albedo;
    float _pad0;              // pad to 16 bytes

    float Roughness;
    float Metallic;
    glm::vec2 _pad1;          // pad to 16 bytes

    glm::vec3 EmissionColor;
    float _pad2;              // pad to 16 bytes

    float EmissionPower;
    int _pad3[3];             // pad to next multiple of 16

    glm::vec3 GetEmission() const { return EmissionColor * EmissionPower; }
};

struct alignas(16) Sphere
{
	glm::vec3 Position{ 0.0f };
	float Radius = 0.5f;
	int MaterialIndex = 0;
	int _pad[3]{};
};

struct Scene
{
	std::vector<Sphere> Spheres;
	std::vector<Material> Materials;
};