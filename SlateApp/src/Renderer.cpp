#include "Renderer.h"
#include "Slate/Random.h"
#include <execution>
#include <fstream>
#include <string>
#include <array>

#define VK_CHECK(x) assert((x) == VK_SUCCESS)

namespace Utils
{
	static u32 ConvertToRGBA(const glm::vec4& color)
	{
		u8 r = (u8)(color.r * 255.0f);
		u8 g = (u8)(color.g * 255.0f);
		u8 b = (u8)(color.b * 255.0f);
		u8 a = (u8)(color.a * 255.0f);

		return (a << 24) | (b << 16) | (g << 8) | r;
	}

	static u32 PCG_Hash(u32 input)
	{
		u32 state = input * 747796405u + 2891336453u;
		u32 word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
		return (word >> 22) ^ word;
	}

	static float RandomFloat(u32& seed)
	{
		seed = PCG_Hash(seed);
		return (float)seed / (float)UINT32_MAX;
	}

	static glm::vec3 FastInUnitSphere(u32& seed)
	{
		return glm::normalize(glm::vec3(
			RandomFloat(seed) * 2.0f - 1.0f,
			RandomFloat(seed) * 2.0f - 1.0f,
			RandomFloat(seed) * 2.0f - 1.0f
		));
	}

	static void TransitionImageLayout(
		VkCommandBuffer cmd,
		VkImage image,
		VkImageLayout oldLayout,
		VkImageLayout newLayout)
	{
		VkImageMemoryBarrier barrier{};
		barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		barrier.oldLayout = oldLayout;
		barrier.newLayout = newLayout;
		barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.image = image;
		barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		barrier.subresourceRange.baseMipLevel = 0;
		barrier.subresourceRange.levelCount = 1;
		barrier.subresourceRange.baseArrayLayer = 0;
		barrier.subresourceRange.layerCount = 1;

		VkPipelineStageFlags srcStage = 0;
		VkPipelineStageFlags dstStage = 0;

		if (oldLayout == VK_IMAGE_LAYOUT_UNDEFINED && newLayout == VK_IMAGE_LAYOUT_GENERAL)
		{
			barrier.srcAccessMask = 0;
			barrier.dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
			srcStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
			dstStage = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
		}
		else if (oldLayout == VK_IMAGE_LAYOUT_GENERAL && newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
		{
			barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
			barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
			srcStage = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
			dstStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
		}
		else if (oldLayout == VK_IMAGE_LAYOUT_UNDEFINED && newLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)
		{
			barrier.srcAccessMask = 0;
			barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
			srcStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
			dstStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
		}
		else if (oldLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
		{
			barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
			barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
			srcStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
			dstStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
		}
		else if (oldLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL && newLayout == VK_IMAGE_LAYOUT_GENERAL)
		{
			barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
			barrier.dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
			srcStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
			dstStage = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
		}
		else
		{
			assert(false && "Unsupported layout transition!");
		}

		vkCmdPipelineBarrier(
			cmd,
			srcStage, dstStage,
			0,
			0, nullptr,
			0, nullptr,
			1, &barrier
		);
	}

	static u32 FindMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags properties)
	{
		VkPhysicalDeviceMemoryProperties memProperties;
		vkGetPhysicalDeviceMemoryProperties(Slate::Application::GetPhysicalDevice(), &memProperties);

		for (uint32_t i = 0; i < memProperties.memoryTypeCount; i++)
		{
			if ((typeFilter & (1 << i)) &&
				(memProperties.memoryTypes[i].propertyFlags & properties) == properties)
			{
				return i;
			}
		}

		assert(false && "Failed to find suitable memory type!");
		return 0;
	}

	static std::vector<char> LoadShader(const std::string& filepath)
	{
		std::ifstream file(filepath, std::ios::ate | std::ios::binary);

		if (!file.is_open())
			throw std::runtime_error("Failed to open shader file: " + filepath);

		size_t fileSize = static_cast<size_t>(file.tellg());
		std::vector<char> buffer(fileSize);

		file.seekg(0);
		file.read(buffer.data(), fileSize);

		file.close();
		return buffer;
	}
}

void Renderer::UploadBuffers()
{
	CleanupDescriptorResources();
	CleanupPipelines();

	CreateComputePipeline();
	CreateDescriptorResources();
}

void Renderer::OnResize(u32 width, u32 height)
{
	if (m_FinalImage && m_FinalImage->GetWidth() == width && m_FinalImage->GetHeight() == height)
		return;

	m_FinalImage = std::make_shared<Slate::Image>(width, height, Slate::ImageFormat::RGBA, nullptr, true);
	m_AccumImage = std::make_shared<Slate::Image>(width, height, Slate::ImageFormat::RGBA32F, nullptr, true);

	CleanupDescriptorResources();
	CleanupPipelines();

	m_OutputImageLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	CreateComputePipeline();
	CreateDescriptorResources();

	ResetFrameIndex();
}

void Renderer::Render(const Scene& scene, const Camera& camera)
{
	m_ActiveScene = &scene;
	m_ActiveCamera = &camera;

	if (m_OutputImageLayout == VK_IMAGE_LAYOUT_UNDEFINED)
	{
		VkCommandBuffer layoutCmd = Slate::Application::GetCommandBuffer(true);
		Utils::TransitionImageLayout(layoutCmd, m_FinalImage->GetHandle(),
			VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
		Utils::TransitionImageLayout(layoutCmd, m_AccumImage->GetHandle(),
			VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
		m_OutputImageLayout = VK_IMAGE_LAYOUT_GENERAL;
		Slate::Application::FlushCommandBuffer(layoutCmd);
	}
	else if (m_OutputImageLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
	{
		VkCommandBuffer layoutCmd = Slate::Application::GetCommandBuffer(true);
		Utils::TransitionImageLayout(layoutCmd, m_FinalImage->GetHandle(),
			VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL);
		m_OutputImageLayout = VK_IMAGE_LAYOUT_GENERAL;
		Slate::Application::FlushCommandBuffer(layoutCmd);
	}

	VkCommandBuffer cmd = Slate::Application::GetCommandBuffer(true);

	void* data;
	vkMapMemory(Slate::Application::GetDevice(), m_CameraBufferMemory, 0, sizeof(GPUCamera), 0, &data);

	GPUCamera gpuCam
	{
		camera.GetInverseProjection(),
		camera.GetInverseView(),
		camera.GetPosition(),
		(int)m_FrameIndex
	};

	memcpy(data, &gpuCam, sizeof(GPUCamera));
	vkUnmapMemory(Slate::Application::GetDevice(), m_CameraBufferMemory);

	vkMapMemory(Slate::Application::GetDevice(), m_SettingsBufferMemory, 0, sizeof(Settings), 0, &data);
	memcpy(data, &m_Settings, sizeof(Settings));
	vkUnmapMemory(Slate::Application::GetDevice(), m_SettingsBufferMemory);

	DispatchCompute(cmd);

	// Transition for reading
	Utils::TransitionImageLayout(cmd, m_FinalImage->GetHandle(),
		m_OutputImageLayout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	m_OutputImageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

	Slate::Application::FlushCommandBuffer(cmd);

	if (m_Settings.Accumulate)
		m_FrameIndex++;
	// else
		//m_FrameIndex = 1;
}

void Renderer::CreateComputePipeline()
{
	auto device = Slate::Application::GetDevice();

	// Load SPIR-V compute shader
	std::vector<char> shaderCode = Utils::LoadShader("assets/shaders/raytrace.comp.spv");

	VkShaderModuleCreateInfo shaderModuleInfo{};
	shaderModuleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
	shaderModuleInfo.codeSize = shaderCode.size();
	shaderModuleInfo.pCode = reinterpret_cast<const uint32_t*>(shaderCode.data());

	VkShaderModule shaderModule;
	VK_CHECK(vkCreateShaderModule(device, &shaderModuleInfo, nullptr, &shaderModule));

	VkDescriptorSetLayoutBinding bindings[6]{};

	bindings[0].binding = 0;
	bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
	bindings[0].descriptorCount = 1;
	bindings[0].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;

	bindings[1].binding = 1;
	bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
	bindings[1].descriptorCount = 1;
	bindings[1].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;

	bindings[2].binding = 2;
	bindings[2].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
	bindings[2].descriptorCount = 1;
	bindings[2].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;

	bindings[3].binding = 3;
	bindings[3].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
	bindings[3].descriptorCount = 1;
	bindings[3].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;

	bindings[4].binding = 4;
	bindings[4].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
	bindings[4].descriptorCount = 1;
	bindings[4].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;

	bindings[5].binding = 5;
	bindings[5].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
	bindings[5].descriptorCount = 1;
	bindings[5].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;

	VkDescriptorSetLayoutCreateInfo layoutInfo{};
	layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
	layoutInfo.bindingCount = _countof(bindings);
	layoutInfo.pBindings = &bindings[0];

	VK_CHECK(vkCreateDescriptorSetLayout(device, &layoutInfo, nullptr, &m_DescriptorSetLayout));

	// Pipeline Layout
	VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
	pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	pipelineLayoutInfo.setLayoutCount = 1;
	pipelineLayoutInfo.pSetLayouts = &m_DescriptorSetLayout;

	VK_CHECK(vkCreatePipelineLayout(device, &pipelineLayoutInfo, nullptr, &m_ComputePipelineLayout));

	// Pipeline
	VkComputePipelineCreateInfo pipelineInfo{};
	pipelineInfo.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
	pipelineInfo.stage = {
		VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
		nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT,
		shaderModule, "main"
	};
	pipelineInfo.layout = m_ComputePipelineLayout;

	VK_CHECK(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &m_ComputePipeline));

	vkDestroyShaderModule(device, shaderModule, nullptr);
}

void Renderer::CreateDescriptorResources()
{
	auto device = Slate::Application::GetDevice();

	// Pool
	std::array<VkDescriptorPoolSize, 5> poolSizes{};
	poolSizes[0] = { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1 };
	poolSizes[1] = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1 }; // spheres
	poolSizes[2] = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1 }; // materials
	poolSizes[3] = { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1 }; // camera
	poolSizes[4] = { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1 }; // settings

	VkDescriptorPoolCreateInfo poolInfo{};
	poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	poolInfo.maxSets = 1;
	poolInfo.poolSizeCount = static_cast<uint32_t>(poolSizes.size());
	poolInfo.pPoolSizes = poolSizes.data();

	VK_CHECK(vkCreateDescriptorPool(device, &poolInfo, nullptr, &m_DescriptorPool));

	// Allocate
	VkDescriptorSetAllocateInfo allocInfo{};
	allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	allocInfo.descriptorPool = m_DescriptorPool;
	allocInfo.descriptorSetCount = 1;
	allocInfo.pSetLayouts = &m_DescriptorSetLayout;

	VK_CHECK(vkAllocateDescriptorSets(device, &allocInfo, &m_DescriptorSet));

	CreateBuffer(sizeof(Sphere) * m_ActiveScene->Spheres.size(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
		VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
		m_SphereBuffer, m_SphereBufferMemory);
		
	// Map and copy data
	void* data;
	VK_CHECK(vkMapMemory(device, m_SphereBufferMemory, 0, VK_WHOLE_SIZE, 0, &data));

	memcpy(data, m_ActiveScene->Spheres.data(), sizeof(Sphere) * m_ActiveScene->Spheres.size());
	vkUnmapMemory(device, m_SphereBufferMemory);

	CreateBuffer(sizeof(Material) * m_ActiveScene->Materials.size(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
		VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
		m_MaterialBuffer, m_MaterialBufferMemory);

	// Map and copy data
	VK_CHECK(vkMapMemory(device, m_MaterialBufferMemory, 0, VK_WHOLE_SIZE, 0, &data));
	memcpy(data, m_ActiveScene->Materials.data(), sizeof(Material) * m_ActiveScene->Materials.size());
	vkUnmapMemory(device, m_MaterialBufferMemory);

	// Camera buffer (updated every frame — use VK_MEMORY_PROPERTY_HOST_VISIBLE too)
	CreateBuffer(sizeof(GPUCamera), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
		VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
		m_CameraBuffer, m_CameraBufferMemory);

	// Settings buffer
	CreateBuffer(sizeof(Settings), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
		VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
		m_SettingsBuffer, m_SettingsBufferMemory);

	VkWriteDescriptorSet writes[6]{};

	VkDescriptorImageInfo imageInfos[2]{};
	imageInfos[0].imageView = m_FinalImage->GetView();
	imageInfos[0].imageLayout = VK_IMAGE_LAYOUT_GENERAL;

	writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	writes[0].dstSet = m_DescriptorSet;
	writes[0].dstBinding = 0;
	writes[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
	writes[0].descriptorCount = 1;
	writes[0].pImageInfo = &imageInfos[0];

	// Sphere buffer
	VkDescriptorBufferInfo sphereBufferInfo{};
	sphereBufferInfo.buffer = m_SphereBuffer;
	sphereBufferInfo.offset = 0;
	sphereBufferInfo.range = VK_WHOLE_SIZE;

	writes[1] = {};
	writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	writes[1].dstSet = m_DescriptorSet;
	writes[1].dstBinding = 1;
	writes[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
	writes[1].descriptorCount = 1;
	writes[1].pBufferInfo = &sphereBufferInfo;

	// Material buffer (same idea)
	VkDescriptorBufferInfo materialBufferInfo{ m_MaterialBuffer, 0, VK_WHOLE_SIZE };
	writes[2] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_DescriptorSet, 2, 0,
				  1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &materialBufferInfo, nullptr };

	// Camera buffer
	VkDescriptorBufferInfo cameraBufferInfo{ m_CameraBuffer, 0, sizeof(GPUCamera) };
	writes[3] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_DescriptorSet, 3, 0,
				  1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &cameraBufferInfo, nullptr };

	// Settings buffer
	VkDescriptorBufferInfo settingsBufferInfo{ m_SettingsBuffer, 0, sizeof(Settings) };
	writes[4] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_DescriptorSet, 4, 0,
				  1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &settingsBufferInfo, nullptr };

	imageInfos[1].imageView = m_AccumImage->GetView();
	imageInfos[1].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
	writes[5] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_DescriptorSet, 5, 0,
			  1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &imageInfos[1], nullptr, nullptr};

	vkUpdateDescriptorSets(device, _countof(writes), &writes[0], 0, nullptr);
}

void Renderer::CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags properties,
	VkBuffer& buffer, VkDeviceMemory& memory)
{
	auto device = Slate::Application::GetDevice();

	VkBufferCreateInfo bufferInfo{};
	bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	bufferInfo.size = size;
	bufferInfo.usage = usage;
	bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

	VK_CHECK(vkCreateBuffer(device, &bufferInfo, nullptr, &buffer));

	VkMemoryRequirements memRequirements;
	vkGetBufferMemoryRequirements(device, buffer, &memRequirements);

	VkMemoryAllocateInfo allocInfo{};
	allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	allocInfo.allocationSize = memRequirements.size;
	allocInfo.memoryTypeIndex = Utils::FindMemoryType(memRequirements.memoryTypeBits, properties);

	VK_CHECK(vkAllocateMemory(device, &allocInfo, nullptr, &memory));
	VK_CHECK(vkBindBufferMemory(device, buffer, memory, 0));
}

void Renderer::CleanupBuffers() const
{
	auto device = Slate::Application::GetDevice();

	if (m_SphereBuffer != VK_NULL_HANDLE) {
		vkDestroyBuffer(device, m_SphereBuffer, nullptr);
		vkFreeMemory(device, m_SphereBufferMemory, nullptr);
	}

	if (m_MaterialBuffer != VK_NULL_HANDLE) {
		vkDestroyBuffer(device, m_MaterialBuffer, nullptr);
		vkFreeMemory(device, m_MaterialBufferMemory, nullptr);
	}

	if (m_CameraBuffer != VK_NULL_HANDLE) {
		vkDestroyBuffer(device, m_CameraBuffer, nullptr);
		vkFreeMemory(device, m_CameraBufferMemory, nullptr);
	}

	if (m_SettingsBuffer != VK_NULL_HANDLE) {
		vkDestroyBuffer(device, m_SettingsBuffer, nullptr);
		vkFreeMemory(device, m_SettingsBufferMemory, nullptr);
	}
}

void Renderer::DispatchCompute(VkCommandBuffer cmd)
{
	auto device = Slate::Application::GetDevice();

	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_ComputePipeline);
	vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
		m_ComputePipelineLayout, 0, 1, &m_DescriptorSet, 0, nullptr);

	// Workgroup count calculation based on image size and shader local size
	constexpr uint32_t localSizeX = 16; // Must match compute shader's `local_size_x`
	constexpr uint32_t localSizeY = 16; // Must match compute shader's `local_size_y`

	uint32_t groupCountX = (m_FinalImage->GetWidth() + localSizeX - 1) / localSizeX;
	uint32_t groupCountY = (m_FinalImage->GetHeight() + localSizeY - 1) / localSizeY;

	vkCmdDispatch(cmd, groupCountX, groupCountY, 1);
}

void Renderer::CleanupDescriptorResources()
{
	CleanupBuffers();

	auto device = Slate::Application::GetDevice();

	if (m_DescriptorPool != VK_NULL_HANDLE)
	{
		vkDestroyDescriptorPool(device, m_DescriptorPool, nullptr);
		m_DescriptorPool = VK_NULL_HANDLE;
	}

	if (m_DescriptorSetLayout != VK_NULL_HANDLE)
	{
		vkDestroyDescriptorSetLayout(device, m_DescriptorSetLayout, nullptr);
		m_DescriptorSetLayout = VK_NULL_HANDLE;
	}
}

void Renderer::CleanupPipelines() const
{
	auto device = Slate::Application::GetDevice();
	vkDestroyPipeline(device, m_ComputePipeline, nullptr);
	vkDestroyPipelineLayout(device, m_ComputePipelineLayout, nullptr);
}