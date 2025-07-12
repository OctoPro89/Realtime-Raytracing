#include "Slate/Application.h"
#include "Slate/EntryPoint.h"
#include "Slate/Image.h"
#include "Slate/Timer.h"

#include "Renderer.h"
#include "Camera.h"

// Vulkan
#define GLM_FORCE_DEPTH_ZERO_TO_ONE
#define GLM_FORCE_RIGHT_HANDED
#include <glm/gtc/type_ptr.hpp>

using namespace Slate;

class ExampleLayer : public Slate::Layer
{
public:
	ExampleLayer() : m_Camera(45.0f, 0.1f, 100.0f), m_Renderer(Renderer(&m_Scene))
	{
		Material& pinkSphere = m_Scene.Materials.emplace_back();
		pinkSphere.Albedo = { 1.0f, 0.0f, 1.0f };
		pinkSphere.Roughness = 0.0f;

		Material& blueSphere = m_Scene.Materials.emplace_back();
		blueSphere.Albedo = { 0.2f, 0.3f, 1.0f };
		blueSphere.Roughness = 0.1f;

		Material& orangeSphere = m_Scene.Materials.emplace_back();
		orangeSphere.Albedo = { 0.8f, 0.5f, 0.2f };
		orangeSphere.Roughness = 0.1f;
		orangeSphere.EmissionColor = orangeSphere.Albedo;
		orangeSphere.EmissionPower = 2.0f;

		{
			Sphere sphere{};
			sphere.Position = { 0.0f, 0.0f, 0.0f };
			sphere.Radius = 1.0f;
			sphere.MaterialIndex = 0;
			m_Scene.Spheres.push_back(sphere);
		}

		{
			Sphere sphere{};
			sphere.Position = { 2.0f, 0.0f, 0.0f };
			sphere.Radius = 1.0f;
			sphere.MaterialIndex = 2;
			m_Scene.Spheres.push_back(sphere);
		}

		{
			Sphere sphere{};
			sphere.Position = { 0.0f, -101.0f, 0.0f };
			sphere.Radius = 100.0f;
			sphere.MaterialIndex = 1;
			m_Scene.Spheres.push_back(sphere);
		}
	}

	virtual void OnUpdate(float ts) override
	{
		if (m_Camera.OnUpdate(ts))
			m_Renderer.ResetFrameIndex();
	}

	virtual void OnAttach() override
	{
		m_Renderer.OnResize(1, 1);
	}

	virtual void OnDetach() override
	{
		m_Renderer.Shutdown();
	}

	virtual void OnUIRender() override
	{
		ImGui::Begin("Settings");
		ImGui::Text("Last render: %.3fms", m_LastRenderTime);

		if (!m_Rendering)
		{
			if (ImGui::Button("Start Rendering"))
			{
				m_Rendering = true;
			}
		}
		else
		{
			if (ImGui::Button("Stop Rendering"))
			{
				m_Rendering = false;
			}
		}

		if (ImGui::Checkbox("Accumulate", &m_Renderer.GetSettings().Accumulate))
		{
			m_Renderer.ResetFrameIndex();
		}

		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("Accumulates pixels over time to create an image");
		}

		if (ImGui::Button("Upload Buffers"))
		{
			m_Renderer.UploadBuffers();
		}

		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("Uploads the material and geometry settings to the GPU");
		}

		if (ImGui::Button("Reset Accumulator"))
			m_Renderer.ResetFrameIndex();

		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("Resets the accumulated image");
		}

		ImGui::Separator();

		ImGui::Text("Info:\n\tGraphics API: Vulkan\n\tDispatch threads: 16x16 (256 threads)\n\tRenderer Type: GPU Compute Shader");

		ImGui::End();

		ImGui::Begin("Objects");
		for (int i = 0; i < m_Scene.Spheres.size(); i++)
		{
			ImGui::PushID(i);

			Sphere& sphere = m_Scene.Spheres[i];
			ImGui::DragFloat3("Position", glm::value_ptr(sphere.Position), 0.1f);
			ImGui::DragFloat("Radius", &sphere.Radius, 0.1f);
			ImGui::DragInt("Material", &sphere.MaterialIndex, 1.0f, 0, (int)m_Scene.Materials.size() - 1);

			ImGui::Separator();

			ImGui::PopID();
		}

		ImGui::End();

		ImGui::Begin("Materials");

		for (int i = 0; i < m_Scene.Materials.size(); i++)
		{
			ImGui::PushID(i);

			Material& material = m_Scene.Materials[i];
			ImGui::ColorEdit3("Albedo", glm::value_ptr(material.Albedo));
			ImGui::DragFloat("Roughness", &material.Roughness, 0.05f, 0.0f, 1.0f);
			ImGui::DragFloat("Metallic", &material.Metallic, 0.05f, 0.0f, 1.0f);
			ImGui::ColorEdit3("Emission Color", glm::value_ptr(material.EmissionColor));
			ImGui::DragFloat("Emission Power", &material.EmissionPower, 0.05f, 0.0f, FLT_MAX);

			ImGui::Separator();

			ImGui::PopID();
		}

		ImGui::End();

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
		ImGui::Begin("Viewport");

		m_ViewportWidth = (u32)ImGui::GetContentRegionAvail().x;
		m_ViewportHeight = (u32)ImGui::GetContentRegionAvail().y;
		
		auto image = m_Renderer.GetFinalImage();
		if (image)
			ImGui::Image(image->GetDescriptorSet(), { (float)image->GetWidth(), (float)image->GetHeight() },
				ImVec2(0, 1), ImVec2(1, 0));

		ImGui::End();
		ImGui::PopStyleVar();

		if (m_Rendering)
			Render();
	}

	void Render()
	{
		Timer timer;

		m_Renderer.OnResize(m_ViewportWidth, m_ViewportHeight);
		m_Camera.OnResize(m_ViewportWidth, m_ViewportHeight);
		m_Renderer.Render(m_Scene, m_Camera);

		m_LastRenderTime = timer.ElapsedMillis();
	}
private:
	Renderer m_Renderer;
	Camera m_Camera;
	Scene m_Scene;
	u32 m_ViewportWidth = 0, m_ViewportHeight = 0;
	float m_LastRenderTime = 0.0f;
	bool m_Rendering = false;
};

Slate::Application* Slate::CreateApplication(int argc, char** argv)
{
	Slate::ApplicationSpecification spec;
	spec.Name = "Realtime Raytracing - GPU Compute";

	Slate::Application* app = new Slate::Application(spec);
	app->PushLayer<ExampleLayer>();
	app->SetMenubarCallback([app]()
	{
		if (ImGui::BeginMenu("File"))
		{
			if (ImGui::MenuItem("Exit"))
			{
				app->Close();
			}
			ImGui::EndMenu();
		}
	});
	return app;
}