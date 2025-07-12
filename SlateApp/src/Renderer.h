#pragma once

#include <Slate/Image.h>
#include <Slate/Application.h>

#include <memory>
#include <glm/glm.hpp>

#include "Camera.h"
#include "Ray.h"
#include "Scene.h"

class Renderer
{
public:
	struct Settings
	{
		bool Accumulate = true;
		bool SlowRandom = true;
	};
public:
	Renderer(const Scene* active_scene) : m_ActiveScene(active_scene) {}
	
	inline void Shutdown()
	{
		auto device = Slate::Application::GetDevice();

		vkDeviceWaitIdle(device);

		CleanupDescriptorResources();
		CleanupPipelines();
	}

	void UploadBuffers();
	void OnResize(u32 width, u32 height);
	void Render(const Scene& scene, const Camera& camera);

	std::shared_ptr<Slate::Image> GetFinalImage() const { return m_FinalImage; }

	void ResetFrameIndex() { m_FrameIndex = 1; }
	Settings& GetSettings() { return m_Settings; }
private:
	struct HitPayload
	{
		float HitDistance;
		glm::vec3 WorldPosition;
		glm::vec3 WorldNormal;

		int ObjectIndex;
	};

	void CreateComputePipeline();
	void CreateDescriptorResources();
	void DispatchCompute(VkCommandBuffer cmd);
	void CleanupDescriptorResources();
	void CleanupPipelines() const;
	void CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags properties,
		VkBuffer& buffer, VkDeviceMemory& bufferMemory);
	void CleanupBuffers() const;
private:
	std::shared_ptr<Slate::Image> m_FinalImage;
	std::shared_ptr<Slate::Image> m_AccumImage;
	Settings m_Settings;

	const Scene* m_ActiveScene = nullptr;
	const Camera* m_ActiveCamera = nullptr;

	// Vulkan core
	VkPipeline m_ComputePipeline = VK_NULL_HANDLE;
	VkPipelineLayout m_ComputePipelineLayout = VK_NULL_HANDLE;
	VkDescriptorSetLayout m_DescriptorSetLayout = VK_NULL_HANDLE;
	VkDescriptorPool m_DescriptorPool = VK_NULL_HANDLE;
	VkDescriptorSet m_DescriptorSet = VK_NULL_HANDLE;

	VkImageLayout m_OutputImageLayout = VK_IMAGE_LAYOUT_UNDEFINED;

	VkBuffer m_SphereBuffer = VK_NULL_HANDLE;
	VkDeviceMemory m_SphereBufferMemory = VK_NULL_HANDLE;

	VkBuffer m_MaterialBuffer = VK_NULL_HANDLE;
	VkDeviceMemory m_MaterialBufferMemory = VK_NULL_HANDLE;

	VkBuffer m_CameraBuffer = VK_NULL_HANDLE;
	VkDeviceMemory m_CameraBufferMemory = VK_NULL_HANDLE;

	VkBuffer m_SettingsBuffer = VK_NULL_HANDLE;
	VkDeviceMemory m_SettingsBufferMemory = VK_NULL_HANDLE;

	u32 m_FrameIndex = 1;
};