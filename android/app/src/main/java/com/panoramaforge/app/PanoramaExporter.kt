package com.panoramaforge.app

import android.content.Context
import android.net.Uri
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.job
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.io.File

sealed interface ExportResult {
    data class Success(val file: File) : ExportResult
    data class Failure(val message: String) : ExportResult
}

/**
 * Exports a project to PNG through the native tiled renderer.
 *
 * The native layer reads files by path, so content:// sources are first copied into a private
 * cache directory. That directory is removed when the export ends, whatever the outcome.
 */
class PanoramaExporter(private val context: Context) {

    /**
     * @param projectJson project in the schema-1 JSON format; its sourceUri values are replaced.
     * @param sourceUris image id to the URI the user picked for that image.
     * @param output destination file; it appears only when the export completes.
     */
    suspend fun export(
        projectJson: String,
        sourceUris: Map<String, Uri>,
        output: File,
        tileSize: Int = 1024,
    ): ExportResult = withContext(Dispatchers.IO) {
        val cacheDir = File(context.cacheDir, "export-${System.nanoTime()}").apply { mkdirs() }
        val renderHandle = NativePanorama.nativeCreateRenderJob()
        if (renderHandle == 0L) {
            cacheDir.deleteRecursively()
            return@withContext ExportResult.Failure("The native render job could not be created")
        }
        // Cancelling this coroutine asks the native render to stop at the next row band.
        val cancelRegistration = currentCoroutineContext().job.invokeOnCompletion { cause ->
            if (cause != null) NativePanorama.nativeCancelRenderJob(renderHandle)
        }
        try {
            val localProject = try {
                rewriteSources(projectJson, sourceUris, cacheDir)
            } catch (e: Exception) {
                return@withContext ExportResult.Failure(e.message ?: "A source image could not be read")
            }
            output.absoluteFile.parentFile?.mkdirs()
            val written = NativePanorama.nativeRunTiledPng(renderHandle, localProject, output.absolutePath, tileSize)
            if (written) ExportResult.Success(output)
            else ExportResult.Failure(NativePanorama.nativeRenderJobDiagnostic(renderHandle))
        } finally {
            cancelRegistration.dispose()
            NativePanorama.nativeReleaseRenderJob(renderHandle)
            cacheDir.deleteRecursively()
        }
    }

    private fun rewriteSources(projectJson: String, sourceUris: Map<String, Uri>, cacheDir: File): String {
        val root = JSONObject(projectJson)
        val images = root.getJSONArray("images")
        for (index in 0 until images.length()) {
            val image = images.getJSONObject(index)
            val id = image.getString("id")
            val uri = sourceUris[id] ?: throw IllegalArgumentException("No source selected for image $id")
            val target = File(cacheDir, "source-$index.bin")
            val input = context.contentResolver.openInputStream(uri)
                ?: throw IllegalArgumentException("Cannot open the source for image $id")
            input.use { stream -> target.outputStream().use { stream.copyTo(it) } }
            image.put("sourceUri", target.absolutePath)
        }
        return root.toString()
    }
}
